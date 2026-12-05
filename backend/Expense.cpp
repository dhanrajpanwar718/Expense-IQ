#include "Expense.h"

#include <iomanip>
#include <sstream>

namespace {
std::string escapeJson(const std::string& value) {
    std::ostringstream escaped;
    for (unsigned char c : value) {
        switch (c) {
            case '"':  escaped << "\\\""; break;
            case '\\': escaped << "\\\\"; break;
            case '\b': escaped << "\\b"; break;
            case '\f': escaped << "\\f"; break;
            case '\n': escaped << "\\n"; break;
            case '\r': escaped << "\\r"; break;
            case '\t': escaped << "\\t"; break;
            default:
                if (c < 0x20) {
                    constexpr char hex[] = "0123456789abcdef";
                    escaped << "\\u00" << hex[c >> 4] << hex[c & 0x0F];
                } else {
                    escaped << static_cast<char>(c);
                }
        }
    }
    return escaped.str();
}
} // namespace

Expense::Expense(int id, std::string title, double amount,
                 std::string category, std::string date)
    : id_(id), title_(std::move(title)), amount_(amount),
      category_(std::move(category)), date_(std::move(date)) {}

int Expense::getId() const { return id_; }
const std::string& Expense::getTitle() const { return title_; }
double Expense::getAmount() const { return amount_; }
const std::string& Expense::getCategory() const { return category_; }
const std::string& Expense::getDate() const { return date_; }

std::string Expense::toJson() const {
    std::ostringstream json;
    json << std::fixed << std::setprecision(2)
         << "{\"id\":" << id_
         << ",\"title\":\"" << escapeJson(title_) << '"'
         << ",\"amount\":" << amount_
         << ",\"category\":\"" << escapeJson(category_) << '"'
         << ",\"date\":\"" << escapeJson(date_) << "\"}";
    return json.str();
}
