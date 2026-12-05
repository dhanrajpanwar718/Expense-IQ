#include "ExpenseTracker.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
std::string clean(std::string s) {
    for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

bool validDate(const std::string& d) {
    if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (i == 4 || i == 7) continue;
        if (d[i] < '0' || d[i] > '9') return false;
    }
    int month = std::atoi(d.substr(5, 2).c_str());
    int day = std::atoi(d.substr(8, 2).c_str());
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}
} // namespace

ExpenseTracker::ExpenseTracker() : income_(0.0), nextId_(1) {}

double ExpenseTracker::getIncome() const { return income_; }

double ExpenseTracker::getTotal() const {
    double total = 0.0;
    for (const Expense& e : expenses_) total += e.getAmount();
    return total;
}

double ExpenseTracker::getThreshold() const { return income_ * 0.60; }

bool ExpenseTracker::isAlert() const {
    return income_ > 0.0 && getTotal() >= getThreshold();
}

const std::vector<Expense>& ExpenseTracker::getExpenses() const { return expenses_; }

bool ExpenseTracker::setIncome(double income) {
    if (!std::isfinite(income) || income < 0.0 || income > 1'000'000'000'000.0) return false;
    income_ = income;
    save();
    return true;
}

bool ExpenseTracker::addExpense(const std::string& title, double amount,
                                const std::string& category, const std::string& date,
                                std::string& error) {
    if (title.empty() || title.size() > 80) {
        error = "Title must contain 1 to 80 characters.";
        return false;
    }
    if (!std::isfinite(amount) || amount <= 0.0 || amount > 1'000'000'000.0) {
        error = "Amount must be greater than 0 and at most 1000000000.";
        return false;
    }
    if (category.empty() || category.size() > 50) {
        error = "Choose a valid category.";
        return false;
    }
    if (!validDate(date)) {
        error = "Date must use YYYY-MM-DD format.";
        return false;
    }
    expenses_.emplace_back(nextId_, clean(title), amount, clean(category), date);
    ++nextId_;
    save();
    return true;
}

bool ExpenseTracker::deleteExpense(int id) {
    auto it = std::find_if(expenses_.begin(), expenses_.end(),
                           [id](const Expense& e) { return e.getId() == id; });
    if (it == expenses_.end()) return false;
    expenses_.erase(it);
    save();
    return true;
}

std::string ExpenseTracker::stateJson() const {
    std::ostringstream json;
    json << std::fixed << std::setprecision(2)
         << "{\"income\":" << income_
         << ",\"total\":" << getTotal()
         << ",\"threshold\":" << getThreshold()
         << ",\"alert\":" << (isAlert() ? "true" : "false")
         << ",\"expenses\":[";
    bool first = true;
    for (const Expense& e : expenses_) {
        if (!first) json << ',';
        json << e.toJson();
        first = false;
    }
    json << "]}";
    return json.str();
}

void ExpenseTracker::setStoragePath(const std::string& path) { storagePath_ = path; }

bool ExpenseTracker::save() const {
    if (storagePath_.empty()) return true;
    const std::string tmp = storagePath_ + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return false;
        out << std::fixed << std::setprecision(2) << "income\t" << income_ << '\n';
        for (const Expense& e : expenses_)
            out << e.getId() << '\t' << e.getTitle() << '\t' << e.getAmount() << '\t'
                << e.getCategory() << '\t' << e.getDate() << '\n';
        if (!out) return false;
    }
    std::remove(storagePath_.c_str());
    return std::rename(tmp.c_str(), storagePath_.c_str()) == 0;
}

bool ExpenseTracker::load() {
    if (storagePath_.empty()) return false;
    std::ifstream in(storagePath_);
    if (!in) return false;
    std::string line;
    int maxId = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        std::size_t start = 0, pos;
        while ((pos = line.find('\t', start)) != std::string::npos) {
            f.push_back(line.substr(start, pos - start));
            start = pos + 1;
        }
        f.push_back(line.substr(start));
        if (f.size() == 2 && f[0] == "income") {
            double v = std::atof(f[1].c_str());
            if (std::isfinite(v) && v >= 0) income_ = v;
        } else if (f.size() == 5) {
            int id = std::atoi(f[0].c_str());
            double amount = std::atof(f[2].c_str());
            if (id > 0 && std::isfinite(amount) && amount > 0) {
                expenses_.emplace_back(id, f[1], amount, f[3], f[4]);
                maxId = std::max(maxId, id);
            }
        }
    }
    nextId_ = maxId + 1;
    return true;
}
