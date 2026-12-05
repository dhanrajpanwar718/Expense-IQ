FROM gcc:13 AS build
WORKDIR /app
COPY backend ./backend
RUN cd backend && g++ -std=c++17 -O2 -static -pthread main.cpp Expense.cpp ExpenseTracker.cpp -o ExpenseIQ

FROM debian:stable-slim
WORKDIR /app/backend
COPY --from=build /app/backend/ExpenseIQ .
COPY frontend /app/frontend
CMD ["./ExpenseIQ"]
