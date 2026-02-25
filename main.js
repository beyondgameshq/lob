// ----------------------
//  CONFIGURATION BLOCK
// ----------------------

//  Server Configuration
const SERVER_IP = "192.168.110.37"; // change when server IP changes
const SERVER_PORT = 1337;
const WALL_ID = "8";
const POST_PATH = "/442/football/mobile/api/v1/updatescoreresult.php";

//  Serial Settings
const SERIAL_BAUD_RATE = 115200;
const SERIAL_RETRY_INTERVAL = 5000; // ms between reconnect attempts

// ----------------------
//  IMPORTS & GLOBALS
// ----------------------
const { SerialPort } = require("serialport");
const { ReadlineParser } = require("@serialport/parser-readline");
const axios = require("axios");
const express = require("express");
const app = express();
const PC_LISTEN_PORT = 8081;

let port = null;
let parser = null;
let gameActive = false;
let totalScore = 0;

let awaitingEndAck = false;
let endRetryTimer = null;

// ----------------------
//  LOGGING HELPER
// ----------------------
function logSerial(...args) {
  console.log("[Serial]", ...args);
}

// ----------------------
//  CONNECT TO ARDUINO
// ----------------------
async function connectSerial() {
  try {
    const ports = await SerialPort.list();

    const arduinoPort = ports.find(
      (p) =>
        p.manufacturer?.toLowerCase().includes("arduino") ||
        p.path.toLowerCase().includes("usb") ||
        p.path.toLowerCase().includes("com"),
    );

    const chosenPort = arduinoPort ? arduinoPort.path : ports[0]?.path;

    if (!chosenPort) {
      logSerial(" No Arduino found. Retrying in 5s...");
      setTimeout(connectSerial, SERIAL_RETRY_INTERVAL);
      return;
    }

    logSerial(` Auto-detected serial port: ${chosenPort}`);

    port = new SerialPort({ path: chosenPort, baudRate: SERIAL_BAUD_RATE });
    parser = port.pipe(new ReadlineParser({ delimiter: "\n" }));

    port.on("open", () => logSerial(" Serial port opened successfully."));
    port.on("error", (err) => logSerial(" Serial port error:", err.message));

    port.on("close", () => {
      logSerial(" Serial port disconnected. Retrying in 5s...");

      if (gameActive) {
        logSerial(" Game stopped due to serial disconnection.");
        stopGameConnectionErr();
      }

      setTimeout(connectSerial, SERIAL_RETRY_INTERVAL);
    });

    parser.on("data", handleSerialData);
  } catch (err) {
    logSerial(" Serial connection error:", err.message);
    setTimeout(connectSerial, SERIAL_RETRY_INTERVAL);
  }
}

// ----------------------
//  SERIAL MESSAGE HANDLER
// ----------------------
function handleSerialData(line) {
  line = line.replace(/\r/g, "").trim();
  if (!line) return;

  logSerial("→", line);

  if (line.startsWith("SCORE:")) {
    handleLiveScore(line);
  } else if (line === "END") {
    logSerial(" Arduino confirmed END");

    awaitingEndAck = false;
    gameActive = false;

    if (endRetryTimer) {
      clearInterval(endRetryTimer);
      endRetryTimer = null;
    }
  }
}

// ----------------------
//  HANDLE LIVE SCORE FROM ARDUINO
// ----------------------
function handleLiveScore(line) {
  try {
    const [, scorePart] = line.match(/SCORE:(\d+)/) || [];
    if (!scorePart) return;

    const score = parseInt(scorePart);
    totalScore += score; //  Keep running total

    logSerial(` Live score: ${score} | Total: ${totalScore}`);

    // Send both live and total to the server
    sendToServer(score);
  } catch (err) {
    logSerial(" Error parsing SCORE line:", line, err);
  }
}

// ----------------------
//  SEND LIVE SCORE TO SERVER
// ----------------------
async function sendToServer(score) {
  const payload = {
    wall_id: WALL_ID,
    total_score: score, //  live hit
  };

  const url = `http://${SERVER_IP}:${SERVER_PORT}${POST_PATH}`;

  try {
    const res = await axios.post(url, payload, {
      headers: { "Content-Type": "application/json" },
      timeout: 3000,
    });

    console.log(`Sent score=${score} → ${res.status} ${res.statusText}`);
  } catch (err) {
    console.error(
      `Failed score=${score}:`,
      err.response?.status || err.message,
    );
  }
}

// ----------------------
//  GAME CONTROL
// ----------------------
function startGame() {
  if (!port || !port.isOpen) {
    logSerial(" Serial not ready. Cannot start game.");
    return;
  }
  totalScore = 0;
  gameActive = true;
  sendToArduino("START");
  logSerial(" Game started!");
}

function endGame() {
  if (!port || !port.isOpen) {
    logSerial(" Serial not ready. Cannot end game.");
    return;
  }

  if (awaitingEndAck) {
    logSerial(" Already waiting for END confirmation...");
    return;
  }

  logSerial(" Requesting game END...");
  awaitingEndAck = true;
  gameActive = false;

  // Send END immediately
  sendToArduino("END");

  // Retry END every 150ms until Arduino confirms
  endRetryTimer = setInterval(() => {
    if (!awaitingEndAck) {
      clearInterval(endRetryTimer);
      endRetryTimer = null;
      return;
    }

    sendToArduino("END");
  }, 150);
}

function stopGameConnectionErr() {
  gameActive = false;
  awaitingEndAck = false;

  if (endRetryTimer) {
    clearInterval(endRetryTimer);
    endRetryTimer = null;
  }

  logSerial(" Game stopped because of connection error.");
}

// ----------------------
//  SEND COMMAND TO ARDUINO
// ----------------------
function sendToArduino(msg) {
  if (port && port.isOpen) {
    port.write(msg + "\n");
    logSerial("← Sent:", msg);
  } else {
    logSerial(" Cannot send; port not open:", msg);
  }
}

// ----------------------
//  LOCAL API (SERVER → PC → ARDUINO)
// ----------------------
app.get("/start", (req, res) => {
  if (gameActive) {
    res.json({ status: "already_running" });
    return;
  }
  startGame();
  res.json({ status: "started", message: "Game started successfully." });
});

app.get("/stop", (req, res) => {
  if (!gameActive) {
    res.json({ status: "already_stopped" });
    return;
  }
  endGame();
  res.json({ status: "ended", message: "Game ended successfully." });
});

// door control endpoint
app.post("/zeroconf/switch", (req, res) => {
  if (!port || !port.isOpen) {
    return res.status(500).json({ error: "serial_not_ready" });
  }

  sendToArduino("OPENDOOR");

  res.json({ status: "door_open_command_sent" });
});

app.listen(PC_LISTEN_PORT, () =>
  console.log(
    `  Local game controller running at http://localhost:${PC_LISTEN_PORT}`,
  ),
);

// ----------------------
//  START EVERYTHING
// ----------------------
connectSerial();

// For manual control from console (optional)
module.exports = { startGame, endGame, sendToArduino };
