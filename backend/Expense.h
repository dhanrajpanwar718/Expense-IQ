#ifndef EXPENSE_H
#define EXPENSE_H

#include <string>
#include <utility>

class Expense {
public:
    Expense(int id,
            std::string title,
            double amount,
            std::string category,
            std::string date);

    int getId() const;
    const std::string& getTitle() const;
    double getAmount() const;
    const std::string& getCategory() const;
    const std::string& getDate() const;

    std::string toJson() const;

private:
    int id_;
    std::string title_;
    double amount_;
    std::string category_;
    std::string date_;
};

#endif // EXPENSE_H
