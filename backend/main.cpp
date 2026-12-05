// ExpenseIQ - C++ backend + static web server (Windows Winsock / POSIX).
// One program does everything: it serves the website AND the JSON API,
// so you only have to start this one exe and open http://127.0.0.1:8080
#include "ExpenseTracker.h"

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <windows.h>
#else
    #include <arpa/inet.h>
    #include <pthread.h>
    #include <sys/socket.h>
    #include <sys/time.h>
    #include <unistd.h>
#endif

namespace {
#ifdef _WIN32
using Socket = SOCKET;
using SocketLength = int;
constexpr Socket INVALID_SOCKET_VALUE = INVALID_SOCKET;
constexpr int SOCKET_ERROR_VALUE = SOCKET_ERROR;
void closeSocket(Socket s) { closesocket(s); }
std::string socketErrorMessage() { return "Winsock error " + std::to_string(WSAGetLastError()); }

struct Mutex {
    CRITICAL_SECTION cs;
    Mutex() { InitializeCriticalSection(&cs); }
    void lock() { EnterCriticalSection(&cs); }
    void unlock() { LeaveCriticalSection(&cs); }
};
void setRecvTimeout(Socket s, int seconds) {
    DWORD ms = static_cast<DWORD>(seconds * 1000);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
}
#else
using Socket = int;
using SocketLength = socklen_t;
constexpr Socket INVALID_SOCKET_VALUE = -1;
constexpr int SOCKET_ERROR_VALUE = -1;
void closeSocket(Socket s) { close(s); }
std::string socketErrorMessage() { return std::strerror(errno); }

struct Mutex {
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    void lock() { pthread_mutex_lock(&m); }
    void unlock() { pthread_mutex_unlock(&m); }
};
void setRecvTimeout(Socket s, int seconds) {
    timeval tv{};
    tv.tv_sec = seconds;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}
#endif

struct Lock {
    Mutex& m;
    explicit Lock(Mutex& mutex) : m(mutex) { m.lock(); }
    ~Lock() { m.unlock(); }
};

constexpr int FIRST_PORT = 8080;
constexpr int LAST_PORT = 8090;           // used only if 8080 is busy
constexpr std::size_t MAX_REQUEST_SIZE = 1024 * 1024;

ExpenseTracker expenseTracker;
Mutex trackerMutex;
std::string frontendDir;

std::string jsonEscape(const std::string& s) {
    std::ostringstream out;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
        else if (c == '\n') out << "\\n";
        else if (c == '\r') out << "\\r";
        else if (c == '\t') out << "\\t";
        else if (c >= 0x20) out << static_cast<char>(c);
    }
    return out.str();
}

void appendUtf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

unsigned long parseHex4(const std::string& s, std::size_t pos) {
    if (pos + 4 > s.size()) return 0;
    return std::strtoul(s.substr(pos, 4).c_str(), nullptr, 16);
}

std::string getString(const std::string& body, const std::string& key) {
    const std::string marker = "\"" + key + "\"";
    auto pos = body.find(marker);
    if (pos == std::string::npos) return {};
    pos = body.find(':', pos + marker.size());
    if (pos == std::string::npos) return {};
    pos = body.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    std::string value;
    for (++pos; pos < body.size(); ++pos) {
        char c = body[pos];
        if (c == '\\' && pos + 1 < body.size()) {
            char n = body[++pos];
            if (n == 'n') value += '\n';
            else if (n == 'r') value += '\r';
            else if (n == 't') value += '\t';
            else if (n == 'u') {
                unsigned long cp = parseHex4(body, pos + 1);
                pos += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 < body.size() &&
                    body[pos + 1] == '\\' && body[pos + 2] == 'u') {
                    unsigned long lo = parseHex4(body, pos + 3);
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    pos += 6;
                }
                appendUtf8(value, cp);
            } else value += n;
        } else if (c == '"') {
            break;
        } else {
            value += c;
        }
    }
    return value;
}

bool getNumber(const std::string& body, const std::string& key, double& result) {
    const std::string marker = "\"" + key + "\"";
    auto pos = body.find(marker);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + marker.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) ++pos;
    char* end = nullptr;
    result = std::strtod(body.c_str() + pos, &end);
    return end != body.c_str() + pos;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            char hex[3] = {s[i + 1], s[i + 2], 0};
            char* end = nullptr;
            long v = std::strtol(hex, &end, 16);
            if (end && *end == '\0') { out += static_cast<char>(v); i += 2; }
            else out += s[i];
        } else if (s[i] == '+') out += ' ';
        else out += s[i];
    }
    return out;
}

std::string response(int code, const std::string& reason, const std::string& body,
                     const std::string& contentType = "application/json; charset=utf-8",
                     bool headOnly = false) {
    std::ostringstream out;
    out << "HTTP/1.1 " << code << ' ' << reason << "\r\n"
        << "Content-Type: " << contentType << "\r\n"
        << "Access-Control-Allow-Origin: *\r\n"
        << "Access-Control-Allow-Methods: GET, POST, DELETE, OPTIONS\r\n"
        << "Access-Control-Allow-Headers: Content-Type\r\n"
        << "Cache-Control: no-store\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n";
    if (!headOnly) out << body;
    return out.str();
}

std::string errorJson(const std::string& message) {
    return "{\"error\":\"" + jsonEscape(message) + "\"}";
}

std::string mimeType(const std::string& path) {
    auto dot = path.rfind('.');
    std::string ext = dot == std::string::npos ? "" : path.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == "html" || ext == "htm") return "text/html; charset=utf-8";
    if (ext == "css") return "text/css; charset=utf-8";
    if (ext == "js") return "application/javascript; charset=utf-8";
    if (ext == "json") return "application/json; charset=utf-8";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "png") return "image/png";
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "ico") return "image/x-icon";
    return "application/octet-stream";
}

bool fileExists(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return static_cast<bool>(f);
}

std::string serveStatic(const std::string& rawPath, bool headOnly) {
    std::string path = urlDecode(rawPath);
    if (path == "/" || path.empty()) path = "/index.html";
    if (path.find("..") != std::string::npos || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos || path[0] != '/')
        return response(403, "Forbidden", errorJson("Forbidden."));
    std::ifstream file(frontendDir + path, std::ios::binary);
    if (!file) return response(404, "Not Found", errorJson("File not found."));
    std::ostringstream data;
    data << file.rdbuf();
    return response(200, "OK", data.str(), mimeType(path), headOnly);
}

std::string route(const std::string& method, const std::string& target, const std::string& body) {
    const auto q = target.find('?');
    const std::string path = target.substr(0, q);
    if (method == "OPTIONS") return response(204, "No Content", "");

    if (path.rfind("/api/", 0) != 0) {
        if (method == "GET" || method == "HEAD") return serveStatic(path, method == "HEAD");
        return response(404, "Not Found", errorJson("Route not found."));
    }

    Lock guard(trackerMutex);
    if (method == "GET" && path == "/api/health")
        return response(200, "OK", "{\"ok\":true,\"service\":\"ExpenseIQ C++ backend\"}");
    if (method == "GET" && path == "/api/state")
        return response(200, "OK", expenseTracker.stateJson());
    if (method == "POST" && path == "/api/income") {
        double income = 0;
        if (!getNumber(body, "income", income) || income < 0)
            return response(400, "Bad Request", errorJson("Income must be a non-negative number."));
        if (!expenseTracker.setIncome(income))
            return response(400, "Bad Request", errorJson("Income value is not valid."));
        return response(200, "OK", expenseTracker.stateJson());
    }
    if (method == "POST" && path == "/api/expenses") {
        std::string title = getString(body, "title");
        std::string category = getString(body, "category");
        std::string date = getString(body, "date");
        double amount = 0;
        if (!getNumber(body, "amount", amount))
            return response(400, "Bad Request", errorJson("Amount is required."));
        std::string error;
        if (!expenseTracker.addExpense(title, amount, category, date, error))
            return response(400, "Bad Request", errorJson(error));
        return response(201, "Created", expenseTracker.stateJson());
    }
    if (method == "DELETE" && path == "/api/expenses") {
        if (q == std::string::npos)
            return response(400, "Bad Request", errorJson("Provide an expense id."));
        std::string query = target.substr(q + 1);
        auto idPos = query.find("id=");
        if (idPos == std::string::npos)
            return response(400, "Bad Request", errorJson("Provide an expense id."));
        int id = 0;
        try { id = std::stoi(urlDecode(query.substr(idPos + 3))); }
        catch (const std::exception&) { id = 0; }
        if (id <= 0 || !expenseTracker.deleteExpense(id))
            return response(404, "Not Found", errorJson("Expense not found."));
        return response(200, "OK", expenseTracker.stateJson());
    }
    return response(404, "Not Found", errorJson("Route not found."));
}

void serveClient(Socket client) {
    setRecvTimeout(client, 10);  // a silent/idle connection can never hang a worker forever
    std::string request;
    char buffer[8192];
    std::size_t headerEnd = std::string::npos;
    std::size_t contentLength = 0;
    while (request.size() < MAX_REQUEST_SIZE) {
        int got = recv(client, buffer, static_cast<int>(sizeof(buffer)), 0);
        if (got <= 0) break;
        request.append(buffer, static_cast<std::size_t>(got));
        if (headerEnd == std::string::npos) {
            headerEnd = request.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string headers = request.substr(0, headerEnd);
                for (char& c : headers) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                auto cl = headers.find("content-length:");
                if (cl != std::string::npos) {
                    cl += std::strlen("content-length:");
                    while (cl < headers.size() && headers[cl] == ' ') ++cl;
                    try { contentLength = static_cast<std::size_t>(std::stoul(headers.substr(cl))); }
                    catch (...) { contentLength = 0; }
                }
            }
        }
        if (headerEnd != std::string::npos && request.size() >= headerEnd + 4 + contentLength) break;
    }

    if (request.empty()) { closeSocket(client); return; }  // browser pre-connect, nothing to answer

    std::string result;
    if (headerEnd == std::string::npos || request.size() > MAX_REQUEST_SIZE) {
        result = response(400, "Bad Request", errorJson("Invalid or oversized HTTP request."));
    } else {
        std::istringstream firstLine(request.substr(0, request.find("\r\n")));
        std::string method, target, version;
        firstLine >> method >> target >> version;
        const std::string body = request.substr(headerEnd + 4, contentLength);
        result = route(method, target, body);
    }
    std::size_t sent = 0;
    while (sent < result.size()) {
        int n = send(client, result.data() + sent, static_cast<int>(result.size() - sent), 0);
        if (n <= 0) break;
        sent += static_cast<std::size_t>(n);
    }
    closeSocket(client);
}

#ifdef _WIN32
DWORD WINAPI clientThread(LPVOID arg) {
    serveClient(reinterpret_cast<Socket>(arg));
    return 0;
}
bool spawnClient(Socket client) {
    HANDLE h = CreateThread(nullptr, 0, clientThread, reinterpret_cast<LPVOID>(client), 0, nullptr);
    if (!h) return false;
    CloseHandle(h);
    return true;
}
#else
void* clientThread(void* arg) {
    serveClient(static_cast<Socket>(reinterpret_cast<intptr_t>(arg)));
    return nullptr;
}
bool spawnClient(Socket client) {
    pthread_t t;
    if (pthread_create(&t, nullptr, clientThread, reinterpret_cast<void*>(static_cast<intptr_t>(client))) != 0)
        return false;
    pthread_detach(t);
    return true;
}
#endif

std::string findFrontend() {
    const char* candidates[] = {"../frontend", "frontend", "../../frontend", "."};
    for (const char* c : candidates)
        if (fileExists(std::string(c) + "/index.html")) return c;
    return {};
}
} // namespace

int main() {
#ifdef _WIN32
    WSADATA winsockData{};
    int startupResult = WSAStartup(MAKEWORD(2, 2), &winsockData);
    if (startupResult != 0) {
        std::cerr << "Winsock startup failed with error " << startupResult << '\n';
        return 1;
    }
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif

    frontendDir = findFrontend();
    if (frontendDir.empty())
        std::cerr << "WARNING: frontend folder not found. API will work, website will not.\n"
                  << "         Keep the 'frontend' folder next to the 'backend' folder.\n";

    expenseTracker.setStoragePath("expenses_data.txt");
    if (expenseTracker.load())
        std::cout << "Loaded saved data from expenses_data.txt\n";

    Socket server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == INVALID_SOCKET_VALUE) {
        std::cerr << "Could not create socket: " << socketErrorMessage() << '\n';
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

#ifndef _WIN32
    int reuse = 1;   // on Windows SO_REUSEADDR would allow two servers on one port, so skip it
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif

    // Cloud hosts (Render etc.) give the port in the PORT variable and need 0.0.0.0.
    // On your own PC (no PORT variable) it stays on 127.0.0.1, ports 8080-8090.
    const char* envPort = std::getenv("PORT");
    const bool cloud = envPort != nullptr && *envPort != '\0';
    const int firstPort = cloud ? std::atoi(envPort) : FIRST_PORT;
    const int lastPort = cloud ? firstPort : LAST_PORT;

    int port = 0;
    for (int p = firstPort; p <= lastPort; ++p) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(cloud ? INADDR_ANY : INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<unsigned short>(p));
        if (bind(server, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != SOCKET_ERROR_VALUE) {
            port = p;
            break;
        }
        std::cerr << "Port " << p << " is busy (" << socketErrorMessage() << "), trying next...\n";
    }
    if (port == 0) {
        std::cerr << "No free port between " << firstPort << " and " << lastPort << ".\n";
        closeSocket(server);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    if (listen(server, 64) == SOCKET_ERROR_VALUE) {
        std::cerr << "Could not listen: " << socketErrorMessage() << '\n';
        closeSocket(server);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    std::cout << "ExpenseIQ is running.\n"
              << (cloud ? "Listening on port " : "Open this address in your browser:  http://127.0.0.1:") << port << "\n"
              << "Data is saved in expenses_data.txt\n"
              << "Press Ctrl+C (or close this window) to stop.\n" << std::flush;

    while (true) {
        sockaddr_in peer{};
        SocketLength length = sizeof(peer);
        Socket client = accept(server, reinterpret_cast<sockaddr*>(&peer), &length);
        if (client == INVALID_SOCKET_VALUE) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            std::cerr << "accept failed: " << socketErrorMessage() << '\n';
            continue;
        }
        if (!spawnClient(client)) serveClient(client);
    }
}
