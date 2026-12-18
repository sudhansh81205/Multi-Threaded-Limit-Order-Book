(() => {
  "use strict";

  const state = {
    data: null,
    lastSignature: "",
    selectedSide: "BUY",
    orderFilter: "ALL",
    polling: true,
    pollTimer: null,
    depthPoints: [],
  };

  const els = {
    connBadge: document.getElementById("connBadge"),
    connText: document.getElementById("connText"),
    togglePollBtn: document.getElementById("togglePollBtn"),
    logBtn: document.getElementById("logBtn"),
    demoBtn: document.getElementById("demoBtn"),
    resetBtn: document.getElementById("resetBtn"),

    mBestBid: document.getElementById("mBestBid"),
    mBestAsk: document.getElementById("mBestAsk"),
    mSpread: document.getElementById("mSpread"),
    mMidPrice: document.getElementById("mMidPrice"),
    mLastTrade: document.getElementById("mLastTrade"),
    mActiveOrders: document.getElementById("mActiveOrders"),
    mTotalTrades: document.getElementById("mTotalTrades"),
    mTotalVolume: document.getElementById("mTotalVolume"),

    orderForm: document.getElementById("orderForm"),
    sideBuyBtn: document.getElementById("sideBuyBtn"),
    sideSellBtn: document.getElementById("sideSellBtn"),
    autoIdToggle: document.getElementById("autoIdToggle"),
    orderIdInput: document.getElementById("orderIdInput"),
    priceInput: document.getElementById("priceInput"),
    qtyInput: document.getElementById("qtyInput"),
    notionalPreview: document.getElementById("notionalPreview"),
    submitOrderBtn: document.getElementById("submitOrderBtn"),

    simForm: document.getElementById("simForm"),
    simProducers: document.getElementById("simProducers"),
    simOrders: document.getElementById("simOrders"),
    simBasePrice: document.getElementById("simBasePrice"),
    runSimBtn: document.getElementById("runSimBtn"),
    simStats: document.getElementById("simStats"),

    depthCanvas: document.getElementById("depthCanvas"),
    depthTooltip: document.getElementById("depthTooltip"),
    asksContainer: document.getElementById("asksContainer"),
    bidsContainer: document.getElementById("bidsContainer"),
    bookSpread: document.getElementById("bookSpread"),
    bookMid: document.getElementById("bookMid"),
    bookRemQty: document.getElementById("bookRemQty"),

    tradesList: document.getElementById("tradesList"),
    tradeSearch: document.getElementById("tradeSearch"),

    activeOrdersBody: document.getElementById("activeOrdersBody"),
    orderSearch: document.getElementById("orderSearch"),

    modifyModal: document.getElementById("modifyModal"),
    modifyForm: document.getElementById("modifyForm"),
    modifyOrderId: document.getElementById("modifyOrderId"),
    modifyMeta: document.getElementById("modifyMeta"),
    modifyPriceInput: document.getElementById("modifyPriceInput"),
    modifyQtyInput: document.getElementById("modifyQtyInput"),
    closeModifyBtn: document.getElementById("closeModifyBtn"),
    cancelModifyBtn: document.getElementById("cancelModifyBtn"),

    logModal: document.getElementById("logModal"),
    logFilePath: document.getElementById("logFilePath"),
    logContent: document.getElementById("logContent"),
    refreshLogBtn: document.getElementById("refreshLogBtn"),
    closeLogBtn: document.getElementById("closeLogBtn"),

    toastContainer: document.getElementById("toastContainer"),
  };

  function fmtNum(n) {
    if (n === null || n === undefined || Number.isNaN(n)) return "—";
    return Number(n).toLocaleString("en-US");
  }

  function toast(message, kind = "info") {
    const node = document.createElement("div");
    node.className = `toast ${kind}`;
    node.textContent = message;
    els.toastContainer.appendChild(node);
    setTimeout(() => node.remove(), 3400);
  }

  async function api(path, method = "GET", payload = null) {
    const opts = { method, headers: {} };
    if (payload !== null) {
      opts.headers["Content-Type"] = "application/json";
      opts.body = JSON.stringify(payload);
    }
    const res = await fetch(path, opts);
    const text = await res.text();
    let json = null;
    try {
      json = JSON.parse(text);
    } catch {
      json = { ok: res.ok, raw: text };
    }
    if (!res.ok) {
      throw new Error(json.error || `Request failed (${res.status})`);
    }
    return json;
  }

  function setConnectionStatus(mode) {
    els.connBadge.classList.remove("connected", "paused", "offline");
    els.connBadge.classList.add(mode);
    if (mode === "connected") els.connText.textContent = "Connected · Live";
    else if (mode === "paused") els.connText.textContent = "Paused";
    else els.connText.textContent = "Offline";
  }

  function updateNotional() {
    const p = parseInt(els.priceInput.value, 10) || 0;
    const q = parseInt(els.qtyInput.value, 10) || 0;
    els.notionalPreview.textContent = fmtNum(p * q);
  }

  function setSide(side) {
    state.selectedSide = side;
    if (side === "BUY") {
      els.sideBuyBtn.classList.add("active-buy");
      els.sideSellBtn.classList.remove("active-sell");
      els.submitOrderBtn.className = "btn btn-buy btn-full";
      els.submitOrderBtn.textContent = "Submit BUY Order";
    } else {
      els.sideSellBtn.classList.add("active-sell");
      els.sideBuyBtn.classList.remove("active-buy");
      els.submitOrderBtn.className = "btn btn-sell btn-full";
      els.submitOrderBtn.textContent = "Submit SELL Order";
    }
  }

  function renderMetrics(d) {
    els.mBestBid.textContent = d.bestBid > 0 ? fmtNum(d.bestBid) : "—";
    els.mBestAsk.textContent = d.bestAsk > 0 ? fmtNum(d.bestAsk) : "—";
    els.mSpread.textContent = d.spread !== null ? fmtNum(d.spread) : "—";
    els.mMidPrice.textContent = d.midPrice !== null ? Number(d.midPrice).toFixed(2) : "—";
    els.mLastTrade.textContent = d.lastPrice > 0 ? `${fmtNum(d.lastPrice)} × ${fmtNum(d.lastQty)}` : "—";
    els.mActiveOrders.textContent = fmtNum(d.activeOrderCount);
    els.mTotalTrades.textContent = fmtNum(d.tradeCount);
    els.mTotalVolume.textContent = fmtNum(d.totalVolume);

    els.bookSpread.textContent = d.spread !== null ? fmtNum(d.spread) : "—";
    els.bookMid.textContent = d.midPrice !== null ? Number(d.midPrice).toFixed(2) : "—";
    els.bookRemQty.textContent = fmtNum(d.totalRemainingQty);
    els.logFilePath.textContent = d.logFile || "trades.log";

    if (els.autoIdToggle.checked) {
      els.orderIdInput.placeholder = `Auto (#${d.nextSuggestedOrderId})`;
    }
  }

  function renderOrderBook(d) {
    // Asks come sorted lowest -> highest; display highest -> lowest above the spread.
    const asks = d.asks || [];
    const bids = d.bids || [];

    let askCum = 0;
    const askRows = asks.map((lvl) => {
      askCum += lvl.totalQuantity;
      return { ...lvl, cum: askCum };
    });

    let bidCum = 0;
    const bidRows = bids.map((lvl) => {
      bidCum += lvl.totalQuantity;
      return { ...lvl, cum: bidCum };
    });

    const maxCum = Math.max(1, askCum, bidCum);

    if (askRows.length === 0) {
      els.asksContainer.innerHTML = `<div class="empty-state">No ask orders</div>`;
    } else {
      const reversed = [...askRows].reverse();
      els.asksContainer.innerHTML = reversed
        .map((r) => {
          const pct = Math.max(3, (r.cum / maxCum) * 100);
          return `<div class="book-row ask" data-price="${r.price}" title="Click to pre-fill price ${r.price} · IDs: ${r.orderIds.join(", ")}">
            <div class="depth-bar" style="width:${pct.toFixed(1)}%"></div>
            <span class="ask-text">${fmtNum(r.price)}</span>
            <span class="num">${fmtNum(r.totalQuantity)}</span>
            <span class="num muted">${fmtNum(r.cum)}</span>
            <span class="num muted">${r.orderCount}</span>
          </div>`;
        })
        .join("");
    }

    if (bidRows.length === 0) {
      els.bidsContainer.innerHTML = `<div class="empty-state">No bid orders</div>`;
    } else {
      els.bidsContainer.innerHTML = bidRows
        .map((r) => {
          const pct = Math.max(3, (r.cum / maxCum) * 100);
          return `<div class="book-row bid" data-price="${r.price}" title="Click to pre-fill price ${r.price} · IDs: ${r.orderIds.join(", ")}">
            <div class="depth-bar" style="width:${pct.toFixed(1)}%"></div>
            <span class="bid-text">${fmtNum(r.price)}</span>
            <span class="num">${fmtNum(r.totalQuantity)}</span>
            <span class="num muted">${fmtNum(r.cum)}</span>
            <span class="num muted">${r.orderCount}</span>
          </div>`;
        })
        .join("");
    }

    els.asksContainer.scrollTop = els.asksContainer.scrollHeight;
  }

  function renderTrades(d) {
    const query = els.tradeSearch.value.trim();
    const trades = (d.trades || []).filter((t) => {
      if (!query) return true;
      return String(t.buyOrderId).includes(query) || String(t.sellOrderId).includes(query) || String(t.price).includes(query);
    });

    if (trades.length === 0) {
      els.tradesList.innerHTML = `<div class="empty-state">No trades executed yet</div>`;
      return;
    }

    els.tradesList.innerHTML = trades
      .map(
        (t) => `<div class="trade-row">
          <span class="accent-text">${fmtNum(t.price)}</span>
          <span class="num">${fmtNum(t.quantity)}</span>
          <span class="num bid-text">#${t.buyOrderId}</span>
          <span class="num ask-text">#${t.sellOrderId}</span>
        </div>`
      )
      .join("");
  }

  function renderActiveOrders(d) {
    const query = els.orderSearch.value.trim();
    const orders = (d.activeOrders || []).filter((o) => {
      if (state.orderFilter !== "ALL" && o.side !== state.orderFilter) return false;
      if (query && !String(o.id).includes(query)) return false;
      return true;
    });

    if (orders.length === 0) {
      els.activeOrdersBody.innerHTML = `<tr><td colspan="6" class="empty-state">No matching active orders</td></tr>`;
      return;
    }

    els.activeOrdersBody.innerHTML = orders
      .map(
        (o) => `<tr>
          <td>#${o.id}</td>
          <td><span class="side-badge ${o.side === "BUY" ? "buy" : "sell"}">${o.side}</span></td>
          <td class="num ${o.side === "BUY" ? "bid-text" : "ask-text"}">${fmtNum(o.price)}</td>
          <td class="num">${fmtNum(o.quantity)}</td>
          <td class="num muted">${o.sequence}</td>
          <td class="actions-col">
            <div class="row-actions">
              <button type="button" class="btn btn-ghost btn-xs" data-action="modify" data-id="${o.id}" data-side="${o.side}" data-price="${o.price}" data-qty="${o.quantity}">Modify</button>
              <button type="button" class="btn btn-danger-ghost btn-xs" data-action="cancel" data-id="${o.id}">Cancel</button>
            </div>
          </td>
        </tr>`
      )
      .join("");
  }

  function drawDepthChart(d) {
    const canvas = els.depthCanvas;
    const rect = canvas.getBoundingClientRect();
    if (rect.width === 0 || rect.height === 0) return;

    const dpr = window.devicePixelRatio || 1;
    canvas.width = Math.round(rect.width * dpr);
    canvas.height = Math.round(rect.height * dpr);
    const ctx = canvas.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    const w = rect.width;
    const h = rect.height;
    const pad = { top: 14, right: 14, bottom: 26, left: 46 };
    const cw = w - pad.left - pad.right;
    const ch = h - pad.top - pad.bottom;

    ctx.clearRect(0, 0, w, h);

    // Build cumulative bid/ask arrays ordered left -> right by price
    let bCum = 0;
    const bidPtsDesc = (d.bids || []).map((lvl) => {
      bCum += lvl.totalQuantity;
      return { price: lvl.price, cum: bCum, side: "BUY" };
    });
    const bidPts = bidPtsDesc.reverse();

    let aCum = 0;
    const askPts = (d.asks || []).map((lvl) => {
      aCum += lvl.totalQuantity;
      return { price: lvl.price, cum: aCum, side: "SELL" };
    });

    const allPts = [...bidPts, ...askPts];
    if (allPts.length === 0) {
      state.depthPoints = [];
      ctx.fillStyle = "#5d7086";
      ctx.font = "12px " + getComputedStyle(document.body).fontFamily;
      ctx.textAlign = "center";
      ctx.fillText("Submit BUY and SELL orders to visualize depth", w / 2, h / 2);
      return;
    }

    const minP = Math.min(...allPts.map((p) => p.price)) - 1;
    const maxP = Math.max(...allPts.map((p) => p.price)) + 1;
    const maxQ = Math.max(10, bCum, aCum) * 1.12;

    const xOf = (p) => pad.left + ((p - minP) / Math.max(1, maxP - minP)) * cw;
    const yOf = (q) => pad.top + ch - (q / maxQ) * ch;

    // Horizontal grid lines
    ctx.strokeStyle = "rgba(30, 43, 58, 0.7)";
    ctx.lineWidth = 1;
    ctx.fillStyle = "#5d7086";
    ctx.font = "10.5px Consolas, monospace";
    ctx.textAlign = "right";
    for (let i = 0; i <= 4; i++) {
      const val = Math.round((maxQ * i) / 4);
      const y = yOf(val);
      ctx.beginPath();
      ctx.moveTo(pad.left, y);
      ctx.lineTo(w - pad.right, y);
      ctx.stroke();
      ctx.fillText(String(val), pad.left - 6, y + 3);
    }

    const recorded = [];

    // Draw step-area Bids (emerald)
    if (bidPts.length > 0) {
      ctx.beginPath();
      ctx.moveTo(xOf(bidPts[0].price), yOf(0));
      for (let i = 0; i < bidPts.length; i++) {
        const x = xOf(bidPts[i].price);
        const y = yOf(bidPts[i].cum);
        if (i > 0) ctx.lineTo(x, yOf(bidPts[i - 1].cum));
        ctx.lineTo(x, y);
        recorded.push({ x, y, ...bidPts[i] });
      }
      ctx.lineTo(xOf(bidPts[bidPts.length - 1].price), yOf(0));
      ctx.closePath();
      const grad = ctx.createLinearGradient(0, pad.top, 0, pad.top + ch);
      grad.addColorStop(0, "rgba(16, 185, 129, 0.35)");
      grad.addColorStop(1, "rgba(16, 185, 129, 0.03)");
      ctx.fillStyle = grad;
      ctx.fill();

      ctx.beginPath();
      for (let i = 0; i < bidPts.length; i++) {
        const x = xOf(bidPts[i].price);
        const y = yOf(bidPts[i].cum);
        if (i === 0) ctx.moveTo(x, y);
        else {
          ctx.lineTo(x, yOf(bidPts[i - 1].cum));
          ctx.lineTo(x, y);
        }
      }
      ctx.strokeStyle = "#10b981";
      ctx.lineWidth = 2;
      ctx.stroke();
    }

    // Draw step-area Asks (rose)
    if (askPts.length > 0) {
      ctx.beginPath();
      ctx.moveTo(xOf(askPts[0].price), yOf(0));
      for (let i = 0; i < askPts.length; i++) {
        const x = xOf(askPts[i].price);
        const y = yOf(askPts[i].cum);
        if (i > 0) ctx.lineTo(x, yOf(askPts[i - 1].cum));
        ctx.lineTo(x, y);
        recorded.push({ x, y, ...askPts[i] });
      }
      ctx.lineTo(xOf(askPts[askPts.length - 1].price), yOf(0));
      ctx.closePath();
      const grad = ctx.createLinearGradient(0, pad.top, 0, pad.top + ch);
      grad.addColorStop(0, "rgba(244, 63, 94, 0.35)");
      grad.addColorStop(1, "rgba(244, 63, 94, 0.03)");
      ctx.fillStyle = grad;
      ctx.fill();

      ctx.beginPath();
      for (let i = 0; i < askPts.length; i++) {
        const x = xOf(askPts[i].price);
        const y = yOf(askPts[i].cum);
        if (i === 0) ctx.moveTo(x, y);
        else {
          ctx.lineTo(x, yOf(askPts[i - 1].cum));
          ctx.lineTo(x, y);
        }
      }
      ctx.strokeStyle = "#f43f5e";
      ctx.lineWidth = 2;
      ctx.stroke();
    }

    // Mid price dashed line
    if (d.bestBid > 0 && d.bestAsk > 0) {
      const mx = xOf((d.bestBid + d.bestAsk) / 2);
      ctx.setLineDash([4, 4]);
      ctx.strokeStyle = "rgba(56, 189, 248, 0.55)";
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(mx, pad.top);
      ctx.lineTo(mx, pad.top + ch);
      ctx.stroke();
      ctx.setLineDash([]);
    }

    // X-axis price ticks
    ctx.fillStyle = "#5d7086";
    ctx.font = "10.5px Consolas, monospace";
    ctx.textAlign = "center";
    const step = Math.max(1, Math.ceil((maxP - minP) / 8));
    for (let p = Math.ceil(minP); p <= Math.floor(maxP); p += step) {
      ctx.fillText(String(p), xOf(p), h - 8);
    }

    state.depthPoints = recorded;
  }

  function applyState(data) {
    const signature = JSON.stringify(data);
    if (signature === state.lastSignature) return;
    state.lastSignature = signature;
    state.data = data;
    renderMetrics(data);
    renderOrderBook(data);
    renderTrades(data);
    renderActiveOrders(data);
    drawDepthChart(data);
  }

  async function fetchState() {
    try {
      const data = await api("/api/state");
      applyState(data);
      setConnectionStatus(state.polling ? "connected" : "paused");
    } catch {
      setConnectionStatus("offline");
    }
  }

  function startPolling() {
    stopPolling();
    state.polling = true;
    els.togglePollBtn.textContent = "Live";
    setConnectionStatus("connected");
    state.pollTimer = setInterval(fetchState, 600);
  }

  function stopPolling() {
    state.polling = false;
    els.togglePollBtn.textContent = "Paused";
    if (state.pollTimer) {
      clearInterval(state.pollTimer);
      state.pollTimer = null;
    }
    setConnectionStatus("paused");
  }

  async function openLogModal() {
    els.logModal.classList.remove("hidden");
    els.logContent.textContent = "Loading…";
    try {
      const res = await fetch("/api/log");
      const text = await res.text();
      els.logContent.textContent = text || "(log file is currently empty)";
    } catch (err) {
      els.logContent.textContent = `Error loading log: ${err.message}`;
    }
  }

  function openModifyModal(id, side, price, qty) {
    els.modifyOrderId.value = id;
    els.modifyMeta.textContent = `Order #${id} · ${side} · Current: ${fmtNum(price)} × ${fmtNum(qty)}`;
    els.modifyPriceInput.value = price;
    els.modifyQtyInput.value = qty;
    els.modifyModal.classList.remove("hidden");
    els.modifyPriceInput.focus();
  }

  // Event listeners
  els.sideBuyBtn.addEventListener("click", () => setSide("BUY"));
  els.sideSellBtn.addEventListener("click", () => setSide("SELL"));

  els.autoIdToggle.addEventListener("change", () => {
    const isAuto = els.autoIdToggle.checked;
    els.orderIdInput.disabled = isAuto;
    if (isAuto) {
      els.orderIdInput.value = "";
      if (state.data) els.orderIdInput.placeholder = `Auto (#${state.data.nextSuggestedOrderId})`;
    } else {
      els.orderIdInput.value = state.data ? state.data.nextSuggestedOrderId : 1;
      els.orderIdInput.focus();
    }
  });

  els.priceInput.addEventListener("input", updateNotional);
  els.qtyInput.addEventListener("input", updateNotional);

  document.querySelectorAll(".chip").forEach((chip) => {
    chip.addEventListener("click", () => {
      els.qtyInput.value = chip.dataset.qty;
      updateNotional();
    });
  });

  els.orderForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const price = parseInt(els.priceInput.value, 10);
    const quantity = parseInt(els.qtyInput.value, 10);
    const id = els.autoIdToggle.checked ? 0 : parseInt(els.orderIdInput.value, 10);

    els.submitOrderBtn.disabled = true;
    try {
      const res = await api("/api/orders", "POST", { id, side: state.selectedSide, price, quantity });
      if (res.state) applyState(res.state);
      toast(`${state.selectedSide} #${res.orderId} submitted (${price} × ${quantity})`, "ok");
      if (!els.autoIdToggle.checked && res.state) {
        els.orderIdInput.value = res.state.nextSuggestedOrderId;
      }
    } catch (err) {
      toast(err.message, "err");
    } finally {
      els.submitOrderBtn.disabled = false;
    }
  });

  els.simForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const producers = parseInt(els.simProducers.value, 10) || 4;
    const ordersPerProducer = parseInt(els.simOrders.value, 10) || 25;
    const basePrice = parseInt(els.simBasePrice.value, 10) || 104;

    els.runSimBtn.disabled = true;
    try {
      const res = await api("/api/simulate", "POST", { producers, ordersPerProducer, basePrice });
      if (res.state) applyState(res.state);
      const ms = (res.elapsedUs / 1000).toFixed(2);
      const msg = `Dispatched ${res.submitted} orders across ${res.producers} threads in ${ms} ms.`;
      els.simStats.textContent = msg;
      toast(msg, "ok");
    } catch (err) {
      toast(err.message, "err");
    } finally {
      els.runSimBtn.disabled = false;
    }
  });

  // Click price level in order book to pre-fill order entry
  [els.asksContainer, els.bidsContainer].forEach((container) => {
    container.addEventListener("click", (e) => {
      const row = e.target.closest(".book-row");
      if (!row) return;
      els.priceInput.value = row.dataset.price;
      updateNotional();
    });
  });

  // Active order actions (Modify / Cancel)
  els.activeOrdersBody.addEventListener("click", async (e) => {
    const btn = e.target.closest("button[data-action]");
    if (!btn) return;
    const id = parseInt(btn.dataset.id, 10);
    if (btn.dataset.action === "modify") {
      openModifyModal(id, btn.dataset.side, parseInt(btn.dataset.price, 10), parseInt(btn.dataset.qty, 10));
    } else if (btn.dataset.action === "cancel") {
      try {
        const res = await api("/api/orders/cancel", "POST", { id });
        if (res.state) applyState(res.state);
        toast(`Cancelled Order #${id}`, "ok");
      } catch (err) {
        toast(err.message, "err");
      }
    }
  });

  // Modify modal handlers
  els.modifyForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const id = parseInt(els.modifyOrderId.value, 10);
    const price = parseInt(els.modifyPriceInput.value, 10);
    const quantity = parseInt(els.modifyQtyInput.value, 10);
    try {
      const res = await api("/api/orders/modify", "POST", { id, price, quantity });
      if (res.state) applyState(res.state);
      els.modifyModal.classList.add("hidden");
      toast(`Modified Order #${id} → ${price} × ${quantity}`, "ok");
    } catch (err) {
      toast(err.message, "err");
    }
  });

  els.closeModifyBtn.addEventListener("click", () => els.modifyModal.classList.add("hidden"));
  els.cancelModifyBtn.addEventListener("click", () => els.modifyModal.classList.add("hidden"));
  els.modifyModal.addEventListener("click", (e) => {
    if (e.target === els.modifyModal) els.modifyModal.classList.add("hidden");
  });

  // Trade log modal handlers
  els.logBtn.addEventListener("click", openLogModal);
  els.refreshLogBtn.addEventListener("click", openLogModal);
  els.closeLogBtn.addEventListener("click", () => els.logModal.classList.add("hidden"));
  els.logModal.addEventListener("click", (e) => {
    if (e.target === els.logModal) els.logModal.classList.add("hidden");
  });

  // Filters & search
  document.querySelectorAll(".tab-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll(".tab-btn").forEach((b) => b.classList.remove("active"));
      btn.classList.add("active");
      state.orderFilter = btn.dataset.filter;
      if (state.data) renderActiveOrders(state.data);
    });
  });

  els.orderSearch.addEventListener("input", () => {
    if (state.data) renderActiveOrders(state.data);
  });

  els.tradeSearch.addEventListener("input", () => {
    if (state.data) renderTrades(state.data);
  });

  // Topbar actions
  els.togglePollBtn.addEventListener("click", () => {
    if (state.polling) stopPolling();
    else {
      startPolling();
      fetchState();
    }
  });

  els.demoBtn.addEventListener("click", async () => {
    try {
      const res = await api("/api/demo", "POST", {});
      if (res.state) applyState(res.state);
      toast("Loaded demo order book scenario", "ok");
    } catch (err) {
      toast(err.message, "err");
    }
  });

  els.resetBtn.addEventListener("click", async () => {
    try {
      const res = await api("/api/reset", "POST", {});
      if (res.state) applyState(res.state);
      toast("Order book & trade history cleared", "info");
    } catch (err) {
      toast(err.message, "err");
    }
  });

  // Depth chart hover tooltip
  els.depthCanvas.addEventListener("mousemove", (e) => {
    if (!state.depthPoints.length) {
      els.depthTooltip.classList.add("hidden");
      return;
    }
    const rect = els.depthCanvas.getBoundingClientRect();
    const mx = e.clientX - rect.left;
    let nearest = state.depthPoints[0];
    let bestDist = Math.abs(nearest.x - mx);
    for (const pt of state.depthPoints) {
      const dist = Math.abs(pt.x - mx);
      if (dist < bestDist) {
        bestDist = dist;
        nearest = pt;
      }
    }
    if (bestDist > 60) {
      els.depthTooltip.classList.add("hidden");
      return;
    }
    const colorClass = nearest.side === "BUY" ? "bid-text" : "ask-text";
    els.depthTooltip.innerHTML = `<span class="${colorClass}">${nearest.side}</span> · Price <b>${nearest.price}</b> · Cum <b>${fmtNum(nearest.cum)}</b>`;
    els.depthTooltip.style.left = `${Math.min(rect.width - 190, Math.max(8, nearest.x + 12))}px`;
    els.depthTooltip.style.top = `${Math.max(8, nearest.y - 34)}px`;
    els.depthTooltip.classList.remove("hidden");
  });

  els.depthCanvas.addEventListener("mouseleave", () => {
    els.depthTooltip.classList.add("hidden");
  });

  window.addEventListener("resize", () => {
    if (state.data) drawDepthChart(state.data);
  });

  // Boot
  updateNotional();
  fetchState();
  startPolling();
})();
