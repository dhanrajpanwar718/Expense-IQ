#ifndef EXPENSE_TRACKER_H
#define EXPENSE_TRACKER_H

#include "Expense.h"

#include <string>
#include <vector>

class ExpenseTracker {
public:
    ExpenseTracker();

    double getIncome() const;
    double getTotal() const;
    double getThreshold() const;
    bool isAlert() const;
    const std::vector<Expense>& getExpenses() const;

    bool setIncome(double income);
    bool addExpense(const std::string& title, double amount,
                    const std::string& category, const std::string& date,
                    std::string& error);
    bool deleteExpense(int id);

    std::string stateJson() const;

    // File persistence (data survives restarts).
    void setStoragePath(const std::string& path);
    bool load();
    bool save() const;

private:
    double income_;
    int nextId_;
    std::vector<Expense> expenses_;
    std::string storagePath_;
};

#endif // EXPENSE_TRACKER_H
