// ---------------------------------------------------------------------------
// Price Charts - phone side (PebbleKit JS)
//
// Fetches OHLC candles for the current watchlist symbol at three intervals
// (5m / 1h / 1d) and sends the last 10 of each to the watch.
//
// Data sources:
//   * Crypto  (e.g. BTC-USD)  -> Binance  (open access, very reliable)
//   * Stocks / futures / FX   -> Yahoo Finance
// Each source falls back to the other if the first has no data.
// ---------------------------------------------------------------------------

var Clay = require('pebble-clay');
var clayConfig = require('./config');
var clay = new Clay(clayConfig);

// Three screens. Per-source interval/range parameters.
var INTERVALS = [
  { idx: 0, yahoo: { interval: '5m',  range: '1d'  }, binance: '5m' },
  { idx: 1, yahoo: { interval: '60m', range: '1mo' }, binance: '1h' },
  { idx: 2, yahoo: { interval: '1d',  range: '6mo' }, binance: '1d' }
];

var DEFAULT_WATCHLIST = ['BTC-USD', 'AAPL', 'ES=F'];

var watchlist = DEFAULT_WATCHLIST.slice();
var symbolIndex = 0;

function log(msg) { console.log('[PriceCharts] ' + msg); }

// -------------------------- settings / persistence -------------------------

function loadSettings() {
  try {
    var raw = localStorage.getItem('watchlist');
    if (raw) {
      var parsed = raw.split(',')
        .map(function (s) { return s.trim().toUpperCase(); })
        .filter(function (s) { return s.length > 0; });
      if (parsed.length > 0) watchlist = parsed;
    }
  } catch (e) {}

  var saved = parseInt(localStorage.getItem('symbolIndex'), 10);
  if (!isNaN(saved) && saved >= 0 && saved < watchlist.length) {
    symbolIndex = saved;
  } else {
    symbolIndex = 0;
  }
}

function saveSymbolIndex() {
  try { localStorage.setItem('symbolIndex', String(symbolIndex)); } catch (e) {}
}

// ------------------------------ formatting ---------------------------------

function decimalsFor(maxAbs) {
  if (maxAbs >= 1)    return 2;
  if (maxAbs >= 0.01) return 4;
  return 8;
}

function scaleFor(maxAbs) {
  var k = 8;
  while (k > 0 && maxAbs * Math.pow(10, k) > 2e9) k--;
  return Math.pow(10, k);
}

function fmtPrice(v, dec) {
  if (v === null || v === undefined || isNaN(v)) return '';
  var neg = v < 0;
  var a = Math.abs(v);
  var s;
  if (a >= 1000) {
    s = String(Math.round(a)).replace(/\B(?=(\d{3})+(?!\d))/g, ',');
  } else {
    s = a.toFixed(dec);
  }
  return (neg ? '-' : '') + s;
}

function packInt32(arr, value) {
  var v = value | 0;
  arr.push(v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff);
}

// crypto = "XXX-USD" form
function isCrypto(symbol) {
  return /^[A-Z0-9]{2,10}-USD$/.test(symbol);
}

function binanceSymbol(symbol) {
  // BTC-USD -> BTCUSDT (USDT is the liquid pair on Binance)
  return symbol.replace('-USD', 'USDT');
}

// ------------------------------ networking ---------------------------------

function httpGet(url, onJson, onFail) {
  var xhr = new XMLHttpRequest();
  xhr.open('GET', url, true);
  xhr.timeout = 12000;
  xhr.onload = function () {
    if (xhr.status !== 200) { onFail('HTTP ' + xhr.status); return; }
    var json;
    try { json = JSON.parse(xhr.responseText); }
    catch (e) { onFail('parse error'); return; }
    onJson(json);   // run OUTSIDE the try, so downstream errors aren't mislabeled
  };
  xhr.onerror = function () { onFail('network error'); };
  xhr.ontimeout = function () { onFail('timeout'); };
  xhr.send();
}

// ---- Binance (crypto) ----
function fetchBinance(symbol, spec, onDone) {
  var url = 'https://api.binance.com/api/v3/klines?symbol=' +
            binanceSymbol(symbol) + '&interval=' + spec.binance + '&limit=10';
  httpGet(url, function (data) {
    if (!Array.isArray(data) || data.length === 0) { onDone(null, 'empty'); return; }
    var candles = data.map(function (k) {
      return { o: +k[1], h: +k[2], l: +k[3], c: +k[4] };
    }).filter(function (c) {
      return !isNaN(c.o) && !isNaN(c.h) && !isNaN(c.l) && !isNaN(c.c);
    });
    if (candles.length === 0) { onDone(null, 'no candles'); return; }
    if (candles.length > 10) candles = candles.slice(candles.length - 10);
    onDone({ candles: candles, lastPrice: candles[candles.length - 1].c }, null);
  }, function (err) { onDone(null, err); });
}

// ---- Yahoo Finance (stocks / futures / FX, also crypto fallback) ----
function fetchYahoo(symbol, spec, onDone) {
  var hosts = ['query1.finance.yahoo.com', 'query2.finance.yahoo.com'];
  function tryHost(hi) {
    if (hi >= hosts.length) { onDone(null, 'all hosts failed'); return; }
    var url = 'https://' + hosts[hi] + '/v8/finance/chart/' +
              encodeURIComponent(symbol) +
              '?interval=' + spec.yahoo.interval + '&range=' + spec.yahoo.range;
    httpGet(url, function (data) {
      var result = data.chart && data.chart.result && data.chart.result[0];
      if (!result) { tryHost(hi + 1); return; }
      var q = result.indicators.quote[0];
      var ts = result.timestamp || [];
      var candles = [];
      for (var i = 0; i < ts.length; i++) {
        var o = q.open[i], h = q.high[i], l = q.low[i], c = q.close[i];
        if (o === null || h === null || l === null || c === null) continue;
        candles.push({ o: o, h: h, l: l, c: c });
      }
      if (candles.length === 0) { tryHost(hi + 1); return; }
      if (candles.length > 10) candles = candles.slice(candles.length - 10);
      var meta = result.meta || {};
      var last = meta.regularMarketPrice;
      if (last === undefined || last === null) last = candles[candles.length - 1].c;
      onDone({ candles: candles, lastPrice: last }, null);
    }, function (err) {
      tryHost(hi + 1);
    });
  }
  tryHost(0);
}

// Try the best source for this symbol, fall back to the other.
function fetchInterval(symbol, spec, onDone) {
  if (isCrypto(symbol)) {
    fetchBinance(symbol, spec, function (p, err) {
      if (p) { log(symbol + ' ' + spec.binance + ' via Binance: ' + p.candles.length); onDone(p); return; }
      log(symbol + ' Binance failed (' + err + '), trying Yahoo');
      fetchYahoo(symbol, spec, function (p2, err2) {
        if (p2) { log(symbol + ' via Yahoo: ' + p2.candles.length); onDone(p2); }
        else { log(symbol + ' Yahoo failed (' + err2 + ')'); onDone(null); }
      });
    });
  } else {
    fetchYahoo(symbol, spec, function (p, err) {
      if (p) { log(symbol + ' ' + spec.yahoo.interval + ' via Yahoo: ' + p.candles.length); onDone(p); return; }
      log(symbol + ' Yahoo failed (' + err + ')');
      onDone(null);
    });
  }
}

// --------------------------- send to the watch -----------------------------

var sendQueue = [];
var sending = false;

function pump() {
  if (sending || sendQueue.length === 0) return;
  sending = true;
  var msg = sendQueue.shift();
  Pebble.sendAppMessage(msg,
    function () { sending = false; pump(); },
    function () { sending = false; pump(); }
  );
}

function enqueue(msg) { sendQueue.push(msg); pump(); }

function sendStatus(symbol, text) { enqueue({ SYMBOL: symbol, STATUS: text }); }

function buildAndSend(symbol, intervalIdx, payload) {
  var candles = payload.candles;
  var maxAbs = 0;
  for (var i = 0; i < candles.length; i++) {
    maxAbs = Math.max(maxAbs, Math.abs(candles[i].h), Math.abs(candles[i].l));
  }
  var scale = scaleFor(maxAbs);
  var dec = decimalsFor(maxAbs);

  var bytes = [];
  var lo = Infinity, hi = -Infinity;
  for (var j = 0; j < candles.length; j++) {
    var cd = candles[j];
    packInt32(bytes, Math.round(cd.o * scale));
    packInt32(bytes, Math.round(cd.h * scale));
    packInt32(bytes, Math.round(cd.l * scale));
    packInt32(bytes, Math.round(cd.c * scale));
    lo = Math.min(lo, cd.l);
    hi = Math.max(hi, cd.h);
  }

  var firstOpen = candles[0].o;
  var lastClose = candles[candles.length - 1].c;
  var changePct = firstOpen ? ((lastClose - firstOpen) / firstOpen) * 100 : 0;
  var changeStr = (changePct >= 0 ? '+' : '') + changePct.toFixed(2) + '%';

  enqueue({
    SYMBOL: symbol,
    INTERVAL_INDEX: intervalIdx,
    OHLC: bytes,
    COUNT: candles.length,
    LAST_PRICE: fmtPrice(payload.lastPrice, dec),
    CHANGE_PCT: changeStr,
    HI_LABEL: fmtPrice(hi, dec),
    LO_LABEL: fmtPrice(lo, dec)
  });
}

// ------------------------------ orchestration ------------------------------

function fetchAll() {
  if (watchlist.length === 0) watchlist = DEFAULT_WATCHLIST.slice();
  if (symbolIndex >= watchlist.length) symbolIndex = 0;
  var symbol = watchlist[symbolIndex];
  log('fetchAll ' + symbol);
  sendStatus(symbol, 'Loading...');

  INTERVALS.forEach(function (spec) {
    fetchInterval(symbol, spec, function (payload) {
      if (!payload) {
        enqueue({ SYMBOL: symbol, INTERVAL_INDEX: spec.idx, STATUS: 'No data for ' + symbol });
        return;
      }
      buildAndSend(symbol, spec.idx, payload);
    });
  });
}

// -------------------------------- events -----------------------------------

Pebble.addEventListener('ready', function () {
  loadSettings();
  log('ready, watchlist=' + watchlist.join(','));
  fetchAll();
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload || {};
  if ('REQUEST' in p) {
    if (p.REQUEST === 1) {
      symbolIndex = (symbolIndex + 1) % watchlist.length;
      saveSymbolIndex();
    }
    fetchAll();
  }
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;
  var raw = null;
  try {
    var parsed = JSON.parse(decodeURIComponent(e.response));
    if (parsed.WATCHLIST && typeof parsed.WATCHLIST.value === 'string') {
      raw = parsed.WATCHLIST.value;
    }
  } catch (err2) {}

  if (raw) {
    var list = raw.split(',')
      .map(function (s) { return s.trim().toUpperCase(); })
      .filter(function (s) { return s.length > 0; });
    if (list.length > 0) {
      watchlist = list;
      symbolIndex = 0;
      try {
        localStorage.setItem('watchlist', watchlist.join(','));
        localStorage.setItem('symbolIndex', '0');
      } catch (err3) {}
      fetchAll();
    }
  }
}); 
