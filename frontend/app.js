// Served by the C++ backend -> same origin ("/api"). If index.html is opened
// directly from disk (file://), fall back to the default backend address.
const API = location.protocol === "file:" ? "http://127.0.0.1:8080/api" : "/api";
const $ = (id) => document.getElementById(id);
const money = (n) => new Intl.NumberFormat("en-IN", {style:"currency",currency:"INR",maximumFractionDigits:2}).format(Number(n || 0));
let currentState = {income:0, expenses:[], total:0, threshold:0, alert:false};

$("todayLabel").textContent = new Date().toLocaleDateString("en-IN",{day:"numeric",month:"short",year:"numeric"});
$("dateInput").value = new Date().toISOString().slice(0,10);

function toast(message) {
  const node = $("toast");
  node.textContent = message;
  node.classList.add("show");
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => node.classList.remove("show"), 2600);
}

async function api(path, options = {}) {
  const response = await fetch(API + path, {
    ...options,
    headers: {"Content-Type":"application/json", ...(options.headers || {})}
  });
  let data = {};
  try { data = await response.json(); } catch (_) {}
  if (!response.ok) throw new Error(data.error || "Request failed");
  return data;
}

function render(state) {
  currentState = state;
  $("incomeValue").textContent = money(state.income);
  $("expenseValue").textContent = money(state.total);
  $("balanceValue").textContent = money(Number(state.income) - Number(state.total));
  $("incomeInput").value = state.income ? state.income : "";
  $("expenseCount").textContent = `${state.expenses.length} item${state.expenses.length === 1 ? "" : "s"}`;
  const percent = state.income > 0 ? (state.total / state.income) * 100 : 0;
  $("budgetPercent").textContent = `${Math.round(percent)}%`;
  $("budgetFill").style.width = `${Math.min(100, Math.max(0, percent))}%`;
  $("budgetFill").classList.toggle("over", state.alert);
  $("spentLabel").textContent = `${money(state.total)} spent`;
  $("thresholdLabel").textContent = `Alert at ${money(state.threshold)}`;
  $("alertBox").classList.toggle("hidden", !state.alert);
  $("alertText").textContent = `You've spent ${money(state.total)}, which is ${percent.toFixed(1)}% of your ${money(state.income)} income. Review your remaining budget.`;
  const list = $("expenseList");
  if (!state.expenses.length) {
    list.innerHTML = '<p class="empty-state">No expenses yet. Add your first expense above.</p>';
    return;
  }
  list.innerHTML = "";
  for (const expense of [...state.expenses].sort((a,b) => b.date.localeCompare(a.date) || b.id-a.id)) {
    const row = document.createElement("div");
    row.className = "expense-row";
    const main = document.createElement("div");
    main.className = "expense-main";
    const icon = document.createElement("div");
    icon.className = "category-icon";
    icon.textContent = (expense.category.split(" ")[0] || "📦");
    const desc = document.createElement("div");
    desc.style.minWidth = "0";
    const name = document.createElement("div");
    name.className = "expense-name";
    name.textContent = expense.title;
    const meta = document.createElement("div");
    meta.className = "expense-meta";
    meta.textContent = `${expense.category} · ${expense.date}`;
    desc.append(name,meta); main.append(icon,desc);
    const amount = document.createElement("div");
    amount.className = "expense-amount";
    amount.textContent = `−${money(expense.amount)}`;
    const del = document.createElement("button");
    del.className = "delete-btn"; del.type = "button"; del.textContent = "Delete";
    del.addEventListener("click", async () => {
      if (!confirm(`Delete "${expense.title}"?`)) return;
      try { await api(`/expenses?id=${encodeURIComponent(expense.id)}`, {method:"DELETE"}); await refresh(); toast("Expense deleted."); }
      catch (e) { toast(e.message); }
    });
    row.append(main,amount,del); list.append(row);
  }
}

async function refresh() {
  const state = await api("/state");
  render(state);
}

$("incomeForm").addEventListener("submit", async (event) => {
  event.preventDefault();
  const income = Number($("incomeInput").value);
  if (!Number.isFinite(income) || income < 0) return toast("Enter a valid non-negative income.");
  try { await api("/income",{method:"POST",body:JSON.stringify({income})}); await refresh(); toast("Income saved."); }
  catch (e) { toast(e.message); }
});

$("expenseForm").addEventListener("submit", async (event) => {
  event.preventDefault();
  const title = $("titleInput").value.trim();
  const amount = Number($("amountInput").value);
  const date = $("dateInput").value;
  const category = $("categoryInput").value;
  if (!title) return toast("Enter an expense name.");
  if (!Number.isFinite(amount) || amount <= 0) return toast("Amount must be greater than zero.");
  if (!date) return toast("Choose a date.");
  try {
    await api("/expenses",{method:"POST",body:JSON.stringify({title,amount,date,category})});
    $("titleInput").value = ""; $("amountInput").value = "";
    await refresh(); toast("Expense added.");
  } catch (e) { toast(e.message); }
});

function setConnected(ok) {
  const pill = document.querySelector(".live-pill");
  if (pill) pill.innerHTML = ok ? "<i></i> C++ connected" : "<i style=\"background:#f87171\"></i> Backend offline";
}

async function startup() {
  try { await refresh(); setConnected(true); }
  catch (e) {
    setConnected(false);
    $("expenseList").innerHTML = '<p class="empty-state">Cannot connect to the C++ backend. Run start.bat (or backend\\ExpenseIQ.exe), then open http://127.0.0.1:8080</p>';
    toast("C++ server not connected.");
    setTimeout(startup, 3000);   // keep retrying, page recovers by itself once backend starts
  }
}
startup();
