@echo off
setlocal
cd /d "%~dp0"

where g++ >nul 2>nul
if errorlevel 1 (
    echo ERROR: g++ was not found. Install MSYS2 / MinGW-w64 and add its bin folder to PATH.
    echo See README.txt, Step 1.
    pause
    exit /b 1
)

taskkill /f /im ExpenseIQ.exe >nul 2>nul

echo Building ExpenseIQ...
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -static main.cpp Expense.cpp ExpenseTracker.cpp -lws2_32 -o ExpenseIQ.exe
if errorlevel 1 (
    echo.
    echo BUILD FAILED. Copy the red error text above and send it for help.
    pause
    exit /b 1
)
echo Build successful: backend\ExpenseIQ.exe
if /i not "%~1"=="nopause" pause
