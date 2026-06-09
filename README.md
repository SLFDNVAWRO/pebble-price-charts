# Price Charts — a Pebble watch app

A candlestick price viewer for your **Pebble Time 2**. Works for stocks, futures,
crypto, and FX. Three screens (5-minute, 1-hour, 1-day), each showing the last
10 candles, auto-scaled to fit the display.

## What it does

- **Three interval screens:** 5M, 1H, 1D — switch with the **UP / DOWN** buttons.
- **Candlestick chart** of the last 10 intervals, auto-sized so the candles always
  fill the screen (high/low price labels shown on the right).
- **Watchlist:** put any symbols you want in the settings page; press **SELECT**
  to jump to the next symbol.
- **Refresh:** hold **SELECT** to re-fetch the current symbol.
- Header shows the symbol, current price, and the % change across the 10 candles
  (green up / red down).

## Buttons

| Button | Action |
|---|---|
| UP | Previous interval (1D → 1H → 5M) |
| DOWN | Next interval (5M → 1H → 1D) |
| SELECT (tap) | Next symbol in your watchlist |
| SELECT (hold) | Refresh current symbol |
| BACK | Exit |

## Symbols (Yahoo Finance ticker format)

| Type | Examples |
|---|---|
| Crypto | `BTC-USD`, `ETH-USD`, `SOL-USD` |
| Stocks / ETFs | `AAPL`, `NVDA`, `SPY`, `TSLA` |
| Futures | `ES=F` (S&P 500), `NQ=F` (Nasdaq), `CL=F` (oil), `GC=F` (gold) |
| FX | `EURUSD=X`, `GBPUSD=X` |

Set your watchlist in the Pebble phone app: **open the app's Settings**, type
symbols separated by commas (e.g. `BTC-USD,AAPL,ES=F`), and Save.

---

## How to build & install (you've never built a Pebble app — start here)

The app source is standard Pebble C + PebbleKit JS. You don't need to install
anything to use the easiest path.

### Option A — CloudPebble (browser, no setup) ✅ recommended

1. Go to **https://cloudpebble.repebble.com** and sign in with your Pebble /
   Rebble account.
2. Create a new project → choose **"Import"** → **"Upload a .zip"**, OR create a
   blank C project and paste the files in.
   - To upload a zip: select all the files in this folder (`package.json`,
     `wscript`, and the `src/` folder) and zip them, keeping the folder
     structure, then import that zip.
3. Once imported, click **Compile / Run**.
4. To put it on your watch: in the compilation screen use **"Install on phone"**
   (your phone's Pebble app must be connected to the watch over Bluetooth), or
   download the generated `.pbw` file and open it with the Pebble phone app.

### Option B — Local SDK (command line)

1. Install the SDK: follow **https://developer.repebble.com/sdk/** (the
   `pebble` command-line tool, version 5.0.18+).
2. From inside this folder, run:
   ```
   pebble build
   ```
   This produces `build/price-charts.pbw`.
3. Install to your watch (phone connected via the Pebble app):
   ```
   pebble install --phone <YOUR_PHONE_IP>
   ```
   or open the generated `.pbw` with the Pebble phone app.
4. To preview in the emulator for the Time 2 screen:
   ```
   pebble install --emulator emery
   ```

---

## Project layout

```
package.json        App manifest (UUID, platforms, message keys, Clay dependency)
wscript             Standard Pebble build script (don't edit)
src/c/main.c        Watch app: candlestick rendering + buttons + AppMessage
src/pkjs/index.js   Phone side: fetches data (Binance / Yahoo Finance), sends candles
src/pkjs/config.js  Settings page (your watchlist)
```

## How the data works

The watch has no internet of its own. The phone-side JavaScript
(`src/pkjs/index.js`) fetches each interval from Binance (for crypto) or the
Yahoo Finance chart API (stocks, futures, FX), takes
the last 10 candles, packs the OHLC values, and sends them to the watch over
Bluetooth. The watch (`src/c/main.c`) just draws what it receives. Data refreshes
when you open the app, hold SELECT, or change symbol.

## Notes & tweaks

- **No API key needed.** Yahoo Finance is public. If it ever rate-limits, the
  code automatically retries on a second Yahoo host.
- **Markets closed?** Stocks/futures show the most recent session's candles. Crypto
  is 24/7.
- **Change the default watchlist** by editing `defaultValue` in `src/pkjs/config.js`
  and `DEFAULT_WATCHLIST` in `src/pkjs/index.js`.
- **Targets all Pebble models.** Built for `emery` (Time 2) but also compiles for
  color (basalt/chalk) and black-and-white (aplite/diorite) watches. On B/W
  screens, up candles are hollow and down candles are filled.
- The `uuid` in `package.json` is randomly generated for this project; leave it as
  is unless you publish, in which case generate your own.

## License

Released under the MIT License — see [LICENSE](LICENSE). You are free to use, modify, and redistribute it; just keep the copyright notice.
