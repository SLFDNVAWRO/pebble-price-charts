// Clay configuration page shown in the Pebble phone app (Settings -> the app).
module.exports = [
  {
    "type": "heading",
    "defaultValue": "Price Charts"
  },
  {
    "type": "text",
    "defaultValue": "Enter the symbols you want to flip through with the SELECT button. Separate them with commas."
  },
  {
    "type": "section",
    "items": [
      {
        "type": "heading",
        "defaultValue": "Watchlist"
      },
      {
        "type": "input",
        "messageKey": "WATCHLIST",
        "label": "Symbols",
        "defaultValue": "BTC-USD,AAPL,ES=F",
        "attributes": {
          "placeholder": "BTC-USD,AAPL,ES=F",
          "autocapitalize": "characters",
          "autocorrect": "off"
        }
      },
      {
        "type": "text",
        "defaultValue": "Examples — Crypto: BTC-USD, ETH-USD. Stocks: AAPL, NVDA, SPY. Futures: ES=F (S&P), CL=F (oil), GC=F (gold). FX: EURUSD=X. Uses Yahoo Finance ticker format."
      }
    ]
  },
  {
    "type": "submit",
    "defaultValue": "Save"
  }
];
