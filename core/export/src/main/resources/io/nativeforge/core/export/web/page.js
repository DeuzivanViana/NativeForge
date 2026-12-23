// NativeForge web runtime, part 2: the console page (terminal, input, run and stop).
// zlib license (see LICENSE.runtime in the NativeForge sources).
(function () {
  "use strict";
  var $ = function (id) { return document.getElementById(id); };
  var config = JSON.parse($("nf-config").textContent);
  var screenEl = $("screen"), gridEl = $("grid"), main = $("terminal"), form = $("prompt"), input = $("stdin");
  var keyBar = $("keys"), keyInput = $("keyin");
  var statusEl = $("status"), runButton = $("run"), stopButton = $("stop");
  var encoder = new TextEncoder();
  var suspending = NFWasi.supportsSuspending();
  var MAX_LINES = 5000;

  function decodeBase64(text) {
    text = text.replace(/\s+/g, "");
    if (typeof Uint8Array.fromBase64 === "function") return Uint8Array.fromBase64(text);
    var binary = atob(text), out = new Uint8Array(binary.length);
    for (var i = 0; i < binary.length; i++) out[i] = binary.charCodeAt(i);
    return out;
  }

  // ---- Styles: the ANSI codes console programs commonly print. ----
  var PALETTE = ["#3f4451", "#e06c75", "#98c379", "#e5c07b", "#61afef", "#c678dd", "#56b6c2", "#d7dae0",
    "#7f848e", "#ef7b84", "#a5d68a", "#f0cf8f", "#74baf5", "#d68ce9", "#67c5d1", "#ffffff"];
  function color256(n) {
    if (n < 16) return PALETTE[n];
    if (n >= 232) { var g = 8 + (n - 232) * 10; return "rgb(" + g + "," + g + "," + g + ")"; }
    n -= 16;
    var level = function (v) { return v === 0 ? 0 : 55 + v * 40; };
    return "rgb(" + level(Math.floor(n / 36)) + "," + level(Math.floor(n / 6) % 6) + "," + level(n % 6) + ")";
  }
  var PLAIN = {};

  // Returns a new style object, so cells can share and compare styles by identity.
  function applySgr(style, params) {
    var p = params === "" ? [0] : params.split(";").map(function (x) { return parseInt(x, 10) || 0; });
    var s = {};
    for (var key in style) s[key] = style[key];
    for (var i = 0; i < p.length; i++) {
      var c = p[i];
      if (c === 0) s = {};
      else if (c === 1) s.bold = true;
      else if (c === 2) s.dim = true;
      else if (c === 3) s.italic = true;
      else if (c === 4) s.underline = true;
      else if (c === 7) s.inverse = true;
      else if (c === 8) s.hidden = true;
      else if (c === 22) s.bold = s.dim = false;
      else if (c === 23) s.italic = false;
      else if (c === 24) s.underline = false;
      else if (c === 27) s.inverse = false;
      else if (c === 28) s.hidden = false;
      else if (c >= 30 && c <= 37) s.fg = PALETTE[c - 30];
      else if (c >= 90 && c <= 97) s.fg = PALETTE[c - 82];
      else if (c >= 40 && c <= 47) s.bg = PALETTE[c - 40];
      else if (c >= 100 && c <= 107) s.bg = PALETTE[c - 92];
      else if (c === 39) s.fg = null;
      else if (c === 49) s.bg = null;
      else if ((c === 38 || c === 48) && p[i + 1] === 5) { s[c === 38 ? "fg" : "bg"] = color256(p[i + 2] & 255); i += 2; }
      else if ((c === 38 || c === 48) && p[i + 1] === 2) {
        s[c === 38 ? "fg" : "bg"] = "rgb(" + (p[i + 2] & 255) + "," + (p[i + 3] & 255) + "," + (p[i + 4] & 255) + ")";
        i += 4;
      }
    }
    return intern(s);
  }
  // Equal styles share one object: runs of cells are cut only where the style really changes.
  var STYLES = {};
  function intern(s) {
    var key = [s.fg || "", s.bg || "", !!s.bold, !!s.dim, !!s.italic, !!s.underline, !!s.inverse, !!s.hidden].join("|");
    if (key === "||false|false|false|false|false|false") return PLAIN;
    return STYLES[key] || (STYLES[key] = s);
  }

  function paint(span, s) {
    var fg = s.fg, bg = s.bg;
    if (s.inverse) { fg = s.bg || "var(--bg)"; bg = s.fg || "var(--fg)"; }
    if (fg) span.style.color = fg;
    if (bg) span.style.background = bg;
    if (s.bold) span.style.fontWeight = "bold";
    if (s.dim) span.style.opacity = "0.7";
    if (s.italic) span.style.fontStyle = "italic";
    if (s.underline) span.style.textDecoration = "underline";
    if (s.hidden) span.style.visibility = "hidden";
  }

  // ---- Line terminal: lines of spans, for programs that print and read lines. ----
  var term = {
    line: null, text: "", style: PLAIN, state: 0, seq: "", cr: false, homed: false, kind: "",
    reset: function () {
      screen.leave();
      screenEl.textContent = "";
      this.style = PLAIN; this.state = 0; this.text = ""; this.cr = false; this.homed = false;
      this.newLine();
    },
    newLine: function () {
      this.flush();
      this.line = document.createElement("div");
      this.line.className = "line";
      screenEl.appendChild(this.line);
      while (screenEl.childNodes.length > MAX_LINES) screenEl.removeChild(screenEl.firstChild);
    },
    flush: function () {
      if (!this.text) return;
      var span = document.createElement("span");
      // Braille plots only line up when each character takes one cell, which fallback fonts ignore.
      this.text.split(/([\u2800-\u28ff])/).forEach(function (part, i) {
        if (i % 2 === 0) { if (part) span.appendChild(document.createTextNode(part)); return; }
        var cell = document.createElement("span");
        cell.className = "cell";
        cell.textContent = part;
        span.appendChild(cell);
      });
      this.text = "";
      if (this.kind) span.className = this.kind;
      paint(span, this.style);
      this.line.appendChild(span);
    },
    clearLine: function () { this.text = ""; this.line.textContent = ""; },
    backspace: function () {
      if (this.text) { this.text = this.text.slice(0, -1); return; }
      var last = this.line.lastChild;
      if (!last) return;
      if (last.textContent.length > 1) last.textContent = last.textContent.slice(0, -1);
      else this.line.removeChild(last);
    },
    csi: function (seq) {
      var final = seq.charAt(seq.length - 1), params = seq.slice(0, -1);
      if (final === "m") { this.flush(); this.style = applySgr(this.style, params); return; }
      if (final === "H" || final === "f") { this.homed = params === "" || params === "1;1" || params === "0;0"; return; }
      if (final === "J" && (params === "2" || params === "3" || this.homed)) { this.reset(); return; }
      if (final === "K") { this.flush(); if (params === "2") this.clearLine(); }
    },
    char: function (ch) {
      if (ch === "\n") { this.cr = false; this.newLine(); return; }
      if (ch === "\r") { this.cr = true; return; }
      if (ch === "\b") { this.backspace(); return; }
      if (ch < " " && ch !== "\t") return;
      if (this.cr) { this.cr = false; this.clearLine(); }
      this.homed = false;
      this.text += ch;
    },
    // DEC private modes: the alternate screen (curses, full-screen programs), cursor and mouse.
    mode: function (params, on) {
      params.split(";").forEach(function (p) {
        if (p === "1049" || p === "1047" || p === "47") { term.flush(); if (on) screen.enter(); else screen.leave(); }
        else if (p === "25") screen.cursorOn = on;
        else if (p === "1000" || p === "1002" || p === "1003") screen.mouse = on;
        else if (p === "1006") screen.sgrMouse = on;
        // Private: the program's termios ECHO flag (NativeForge's termios.h for web builds).
        else if (p === "7012" && run) run.echo = on;
      });
    },
    write: function (chunk, kind) {
      if (kind !== this.kind) { this.flush(); this.kind = kind; }
      for (var i = 0; i < chunk.length; i++) {
        var ch = chunk.charAt(i);
        if (this.state === 1) { this.state = ch === "[" ? 2 : ch === "]" ? 3 : 0; this.seq = ""; continue; }
        if (this.state === 2) {
          this.seq += ch;
          var code = ch.charCodeAt(0);
          if (code >= 0x40 && code <= 0x7e) {
            this.state = 0;
            var seq = this.seq;
            if (seq.charAt(0) === "?" && (ch === "h" || ch === "l")) this.mode(seq.slice(1, -1), ch === "h");
            else if (screen.active) screen.csi(seq);
            else this.csi(seq);
          } else if (this.seq.length > 32) this.state = 0;
          continue;
        }
        if (this.state === 3) { if (ch === "\x07") this.state = 0; else if (ch === "\x1b") this.state = 4; continue; }
        if (this.state === 4) { this.state = 0; continue; }
        if (ch === "\x1b") { this.state = 1; continue; }
        if (screen.active) screen.char(ch); else this.char(ch);
      }
      if (screen.active) { screen.render(); return; }
      this.flush();
      this.scroll();
    },
    // Once per frame: measuring the page for every printed line would take most of the time.
    scrolling: false,
    scroll: function () {
      if (this.scrolling) return;
      this.scrolling = true;
      requestAnimationFrame(function () { term.scrolling = false; main.scrollTop = main.scrollHeight; });
    },
    lastLine: function () { return this.line ? this.line.textContent : ""; },
  };

  // ---- Glyphs: box drawing and block characters drawn as shapes, so lines join across
  // cells in any font; other non-ASCII characters are boxed to one cell. ----
  var BOX = {};
  function boxes(chars, sides, heavy) { Array.from(chars).forEach(function (c) { BOX[c] = sides + (heavy ? " hv" : ""); }); }
  boxes("─┄┈╌", "l r"); boxes("━┅┉╍═", "l r", true);
  boxes("│┆┊╎", "u d"); boxes("┃┇┋╏║", "u d", true);
  boxes("┌╭╒╓", "r d"); boxes("┏╔", "r d", true);
  boxes("┐╮╕╖", "l d"); boxes("┓╗", "l d", true);
  boxes("└╰╘╙", "u r"); boxes("┗╚", "u r", true);
  boxes("┘╯╛╜", "u l"); boxes("┛╝", "u l", true);
  boxes("├╞╟", "u d r"); boxes("┣╠", "u d r", true);
  boxes("┤╡╢", "u d l"); boxes("┫╣", "u d l", true);
  boxes("┬╤╥", "l r d"); boxes("┳╦", "l r d", true);
  boxes("┴╧╨", "l r u"); boxes("┻╩", "l r u", true);
  boxes("┼╪╫", "u d l r"); boxes("╋╬", "u d l r", true);
  boxes("╴", "l"); boxes("╵", "u"); boxes("╶", "r"); boxes("╷", "d");
  var BLOCKS = { "█": "full", "▀": "up", "▄": "lo", "▌": "le", "▐": "ri", "░": "full s1", "▒": "full s2", "▓": "full s3" };
  function glyph(ch) {
    var span = document.createElement("span");
    if (BOX[ch]) span.className = "g bx " + BOX[ch];
    else if (BLOCKS[ch]) span.className = "g blk " + BLOCKS[ch];
    else { span.className = "g"; span.textContent = ch; }
    return span;
  }

  // ---- Screen: a grid of cells with a cursor, for curses and other full-screen programs. ----
  var screen = {
    active: false, rows: 24, cols: 80, cells: [], dirty: [], y: 0, x: 0, wrap: false, style: PLAIN,
    cursorOn: true, mouse: false, sgrMouse: false, cellW: 8, cellH: 16, shownCursor: null,
    blank: function () { return { ch: " ", s: this.style.bg ? { bg: this.style.bg } : PLAIN }; },
    // Rows and columns that fit, measured with the screen layout shown.
    measure: function () {
      var wasActive = document.body.classList.contains("screen-mode");
      document.body.classList.add("screen-mode");
      var probe = document.createElement("span");
      probe.className = "probe";
      probe.textContent = "MMMMMMMMMM";
      gridEl.appendChild(probe);
      var box = probe.getBoundingClientRect();
      this.cellW = box.width / 10 || 8;
      // Whole pixels per row, so line drawing joins from one row to the next without gaps.
      this.cellH = Math.round(box.height) || 16;
      gridEl.removeChild(probe);
      gridEl.style.setProperty("--cw", this.cellW + "px");
      gridEl.style.setProperty("--ch", this.cellH + "px");
      var size = {
        rows: Math.max(5, Math.min(300, Math.floor(gridEl.clientHeight / this.cellH))),
        cols: Math.max(20, Math.min(500, Math.floor(gridEl.clientWidth / this.cellW))),
      };
      if (!wasActive) document.body.classList.remove("screen-mode");
      return size;
    },
    setSize: function (rows, cols) {
      var old = this.cells;
      this.cells = [];
      for (var y = 0; y < rows; y++) {
        var row = [];
        for (var x = 0; x < cols; x++) row.push(old[y] && old[y][x] ? old[y][x] : { ch: " ", s: PLAIN });
        this.cells.push(row);
      }
      this.rows = rows; this.cols = cols;
      this.y = Math.min(this.y, rows - 1); this.x = Math.min(this.x, cols - 1);
      gridEl.textContent = "";
      this.dirty = [];
      for (var r = 0; r < rows; r++) {
        var el = document.createElement("div");
        el.className = "row";
        gridEl.appendChild(el);
        this.dirty.push(true);
      }
    },
    enter: function () {
      if (this.active) return;
      this.active = true;
      this.style = PLAIN; this.y = 0; this.x = 0; this.wrap = false;
      document.body.classList.add("screen-mode");
      var size = this.measure();
      this.cells = [];
      this.setSize(size.rows, size.cols);
      if (run) run.screen = true;
      // The program read the size from LINES and COLUMNS; tell it when the screen differs.
      reportSize();
    },
    leave: function () {
      if (!this.active) return;
      this.active = false;
      this.mouse = false; this.sgrMouse = false; this.cursorOn = true;
      document.body.classList.remove("screen-mode");
      gridEl.textContent = "";
      if (keyInput === document.activeElement) keyInput.blur();
      main.scrollTop = main.scrollHeight;
    },
    touch: function (y) { this.dirty[y] = true; },
    eraseCells: function (y, from, to) {
      for (var x = from; x < to; x++) this.cells[y][x] = this.blank();
      this.touch(y);
    },
    scrollUp: function (n) {
      for (var i = 0; i < n; i++) {
        this.cells.shift();
        var row = [];
        for (var x = 0; x < this.cols; x++) row.push(this.blank());
        this.cells.push(row);
      }
      for (var y = 0; y < this.rows; y++) this.touch(y);
    },
    lineFeed: function () { if (this.y === this.rows - 1) this.scrollUp(1); else this.y++; },
    char: function (ch) {
      if (ch === "\n") { this.wrap = false; this.lineFeed(); return; }
      if (ch === "\r") { this.wrap = false; this.x = 0; return; }
      if (ch === "\b") { this.wrap = false; if (this.x > 0) this.x--; return; }
      if (ch === "\t") { this.x = Math.min(this.cols - 1, (Math.floor(this.x / 8) + 1) * 8); return; }
      if (ch < " ") return;
      if (this.wrap) { this.wrap = false; this.x = 0; this.lineFeed(); }
      this.cells[this.y][this.x] = { ch: ch, s: this.style };
      this.touch(this.y);
      if (this.x === this.cols - 1) this.wrap = true; else this.x++;
    },
    csi: function (seq) {
      var final = seq.charAt(seq.length - 1), params = seq.slice(0, -1);
      if (/[^0-9;]/.test(params)) return; // other private or intermediate sequences
      var p = params === "" ? [] : params.split(";").map(function (v) { return parseInt(v, 10) || 0; });
      var n = p[0] || 1, self = this;
      var clampY = function (v) { return Math.max(0, Math.min(self.rows - 1, v)); };
      var clampX = function (v) { return Math.max(0, Math.min(self.cols - 1, v)); };
      this.wrap = false;
      switch (final) {
        case "m": this.style = applySgr(this.style, params); return;
        case "H": case "f": this.y = clampY((p[0] || 1) - 1); this.x = clampX((p[1] || 1) - 1); return;
        case "A": this.y = clampY(this.y - n); return;
        case "B": case "e": this.y = clampY(this.y + n); return;
        case "C": case "a": this.x = clampX(this.x + n); return;
        case "D": this.x = clampX(this.x - n); return;
        case "E": this.y = clampY(this.y + n); this.x = 0; return;
        case "F": this.y = clampY(this.y - n); this.x = 0; return;
        case "G": case "`": this.x = clampX(n - 1); return;
        case "d": this.y = clampY(n - 1); return;
        case "J": {
          var mode = p[0] || 0;
          if (mode === 0) { this.eraseCells(this.y, this.x, this.cols); for (var a = this.y + 1; a < this.rows; a++) this.eraseCells(a, 0, this.cols); }
          else if (mode === 1) { this.eraseCells(this.y, 0, this.x + 1); for (var b = 0; b < this.y; b++) this.eraseCells(b, 0, this.cols); }
          else for (var c = 0; c < this.rows; c++) this.eraseCells(c, 0, this.cols);
          return;
        }
        case "K": {
          var k = p[0] || 0;
          if (k === 0) this.eraseCells(this.y, this.x, this.cols);
          else if (k === 1) this.eraseCells(this.y, 0, this.x + 1);
          else this.eraseCells(this.y, 0, this.cols);
          return;
        }
        case "X": this.eraseCells(this.y, this.x, Math.min(this.cols, this.x + n)); return;
        case "P": {
          var rowP = this.cells[this.y];
          rowP.splice(this.x, Math.min(n, this.cols - this.x));
          while (rowP.length < this.cols) rowP.push(this.blank());
          this.touch(this.y);
          return;
        }
        case "@": {
          var rowI = this.cells[this.y];
          for (var i = 0; i < n && this.x < this.cols; i++) rowI.splice(this.x, 0, this.blank());
          rowI.length = this.cols;
          this.touch(this.y);
          return;
        }
        case "L": case "M": {
          for (var j = 0; j < n; j++) {
            var fresh = [];
            for (var x = 0; x < this.cols; x++) fresh.push(this.blank());
            if (final === "L") { this.cells.splice(this.y, 0, fresh); this.cells.length = this.rows; }
            else { this.cells.splice(this.y, 1); this.cells.push(fresh); }
          }
          for (var y = this.y; y < this.rows; y++) this.touch(y);
          return;
        }
        case "S": this.scrollUp(n); return;
        default: return;
      }
    },
    render: function () {
      var cursor = this.cursorOn && run ? this.y * this.cols + this.x : null;
      if (cursor !== this.shownCursor) {
        if (this.shownCursor !== null) this.touch(Math.floor(this.shownCursor / this.cols));
        if (cursor !== null) this.touch(this.y);
        this.shownCursor = cursor;
      }
      for (var y = 0; y < this.rows; y++) {
        if (!this.dirty[y]) continue;
        this.dirty[y] = false;
        var rowEl = gridEl.childNodes[y], row = this.cells[y];
        rowEl.textContent = "";
        var start = 0;
        for (var x = 1; x <= this.cols; x++) {
          var cut = x === this.cols || row[x].s !== row[start].s ||
            (cursor !== null && y === this.y && (x === this.x || x === this.x + 1));
          if (!cut) continue;
          var span = document.createElement("span"), text = "";
          for (var i = start; i < x; i++) {
            var ch = row[i].ch;
            if (ch < "\x7f") { text += ch; continue; }
            // Other characters take exactly one cell, whatever width the font gives them.
            if (text) { span.appendChild(document.createTextNode(text)); text = ""; }
            span.appendChild(glyph(ch));
          }
          if (text) span.appendChild(document.createTextNode(text));
          paint(span, row[start].s);
          if (cursor !== null && y === this.y && start === this.x) span.className = "cursor";
          rowEl.appendChild(span);
          start = x;
        }
      }
    },
  };

  // ---- Running the program. ----
  var compiled = null;
  var run = null; // the current run: { stopped, echo, queue, waiting, notify, sleeping, size }

  function setStatus(text, kind) { statusEl.textContent = text; statusEl.className = "pill " + (kind || ""); }

  function describe(error) {
    var message = String(error && error.message || error);
    if (error instanceof WebAssembly.RuntimeError && /unreachable/.test(message)) return "The program aborted (abort(), a failed assert or a trap).";
    if (error instanceof RangeError && /stack/i.test(message)) return "Stack overflow: too much recursion.";
    if (error instanceof WebAssembly.RuntimeError) return "The program crashed: " + message;
    return message;
  }

  function loadModule() {
    if (!compiled) {
      var element = $("nf-wasm"), bytes = decodeBase64(element.textContent);
      // Large modules (Python) are compressed; see WebExporter.
      compiled = element.dataset.encoding === "gzip"
        ? new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer()
          .then(function (module) { return WebAssembly.compile(module); })
        : WebAssembly.compile(bytes);
    }
    return compiled;
  }

  function deliver(current, value) {
    if (current.waiting) { var resolve = current.waiting; current.waiting = null; resolve(value); }
    else current.queue.push(value);
    if (current.notify) { var wake = current.notify; current.notify = null; wake(true); }
  }

  function send(text) { if (run) deliver(run, encoder.encode(text)); }

  // Full-screen programs learn a new size from an xterm report, "CSI 8 ; rows ; cols t".
  function reportSize() {
    if (!run || !screen.active) return;
    var size = screen.measure();
    if (size.rows !== screen.rows || size.cols !== screen.cols) screen.setSize(size.rows, size.cols);
    if (run.size.rows === size.rows && run.size.cols === size.cols) return;
    run.size = size;
    send("\x1b[8;" + size.rows + ";" + size.cols + "t");
    screen.render();
  }
  var resizeTimer = 0;
  function onResize() { clearTimeout(resizeTimer); resizeTimer = setTimeout(reportSize, 80); }
  window.addEventListener("resize", onResize);
  if (window.visualViewport) window.visualViewport.addEventListener("resize", onResize);

  function start() {
    if (run) return;
    term.reset();
    var size = screen.measure();
    var current = run = { stopped: false, echo: true, queue: [], waiting: null, notify: null, sleeping: null, lastYield: performance.now(), size: size };
    setStatus("Running…", "running");
    runButton.disabled = true;
    stopButton.hidden = !suspending;
    form.hidden = !suspending;
    input.value = "";

    var check = function () { if (current.stopped) throw new NFWasi.Stopped(); };
    var fs = new NFWasi.MemFS();
    (config.files || []).forEach(function (f) { fs.writeFile(f.path, decodeBase64(f.data)); });
    var decoders = { 1: new TextDecoder(), 2: new TextDecoder() };
    var wasi = new NFWasi.Wasi({
      args: [config.program].concat(config.args || []),
      // The terminal size, for curses and other programs that lay out the screen.
      env: (config.env || []).concat(["LINES=" + size.rows, "COLUMNS=" + size.cols]),
      fs: fs,
      write: function (fd, bytes) {
        term.write(decoders[fd].decode(bytes, { stream: true }), fd === 2 ? "err" : "");
        if (!suspending) return undefined;
        check();
        // Let the browser draw now and then; each yield costs a stack switch.
        if (performance.now() - current.lastYield < 30) return undefined;
        return new Promise(function (resolve) { setTimeout(resolve, 0); }).then(function () {
          current.lastYield = performance.now();
          check();
        });
      },
      read: suspending ? function () {
        check();
        if (current.queue.length) return current.queue.shift();
        if (!screen.active && document.activeElement !== input) input.focus({ preventScroll: true });
        return new Promise(function (resolve) { current.waiting = resolve; }).then(function (value) { check(); return value; });
      } : function () {
        if (current.queue.length) return current.queue.shift();
        var answer = window.prompt(term.lastLine() || "Input for " + config.title, "");
        if (answer === null) return null;
        if (current.echo) term.write(answer + "\n", "in");
        return encoder.encode(answer + "\n");
      },
      waitInput: suspending ? function (ms) {
        check();
        if (current.queue.length) return true;
        if (ms <= 0) {
          // Programs that poll without waiting (nodelay) still let the page draw and take keys.
          if (performance.now() - current.lastYield < 30) return false;
          return new Promise(function (resolve) { setTimeout(resolve, 0); }).then(function () {
            current.lastYield = performance.now();
            check();
            return current.queue.length > 0;
          });
        }
        return new Promise(function (resolve) {
          var timer = ms === Infinity ? 0 : setTimeout(function () { current.notify = null; resolve(false); }, ms);
          current.notify = function (value) { clearTimeout(timer); resolve(value); };
        }).then(function (value) { current.lastYield = performance.now(); check(); return value; });
      } : null,
    });
    if (suspending) {
      wasi.sleep = function (ms) {
        return new Promise(function (resolve) {
          current.sleeping = resolve;
          setTimeout(resolve, ms);
        }).then(function () { current.sleeping = null; current.lastYield = performance.now(); check(); });
      };
    }

    var finish = function (text, kind, error) {
      [1, 2].forEach(function (fd) { var rest = decoders[fd].decode(); if (rest) term.write(rest, fd === 2 ? "err" : ""); });
      // A program that ends without endwin() leaves its last screen; errors go below it.
      if (error && screen.active) screen.leave();
      if (error) term.write((term.lastLine() ? "\n" : "") + error + "\n", "err");
      setStatus(text, kind);
      run = null;
      if (screen.active) screen.render();
      runButton.disabled = false;
      stopButton.hidden = true;
      form.hidden = true;
    };
    // Synchronous browsers block while the program runs: show "Running…" first.
    setTimeout(function () {
      loadModule()
        .then(function (m) { return wasi.start(m, suspending); })
        .then(function (code) {
          finish(code === 0 ? "Finished" : "Exited with code " + code, code === 0 ? "ok" : "warn");
        }, function (error) {
          if (error instanceof NFWasi.Stopped) finish("Stopped", "warn");
          else finish("Crashed", "error", describe(error));
        });
    }, suspending ? 0 : 30);
  }

  function stop() {
    var current = run;
    if (!current) return;
    current.stopped = true;
    if (current.sleeping) current.sleeping();
    deliver(current, null);
  }

  form.addEventListener("submit", function (event) {
    event.preventDefault();
    if (!run) return;
    var text = input.value;
    input.value = "";
    if (run.echo) term.write(text + "\n", "in");
    deliver(run, encoder.encode(text + "\n"));
  });
  input.addEventListener("keydown", function (event) {
    if (event.key === "d" && event.ctrlKey && run) { event.preventDefault(); deliver(run, null); }
  });
  $("eof").addEventListener("click", function () { if (run) { deliver(run, null); input.focus(); } });
  runButton.addEventListener("click", start);
  stopButton.addEventListener("click", stop);
  main.addEventListener("click", function () {
    if (run && suspending && !screen.active && !window.getSelection().toString()) input.focus({ preventScroll: true });
  });
  $("hint").textContent = suspending ? "" : "Input is asked in a dialog in this browser.";

  // ---- Keys for full-screen programs: sent at once, as an xterm sends them. ----
  var KEYS = {
    ArrowUp: "\x1b[A", ArrowDown: "\x1b[B", ArrowRight: "\x1b[C", ArrowLeft: "\x1b[D",
    Home: "\x1b[H", End: "\x1b[F", PageUp: "\x1b[5~", PageDown: "\x1b[6~", Insert: "\x1b[2~", Delete: "\x1b[3~",
    Backspace: "\x7f", Tab: "\t", Enter: "\r", Escape: "\x1b",
    F1: "\x1bOP", F2: "\x1bOQ", F3: "\x1bOR", F4: "\x1bOS", F5: "\x1b[15~", F6: "\x1b[17~", F7: "\x1b[18~",
    F8: "\x1b[19~", F9: "\x1b[20~", F10: "\x1b[21~", F11: "\x1b[23~", F12: "\x1b[24~",
  };
  function keySequence(event) {
    if (event.key === "Tab" && event.shiftKey) return "\x1b[Z";
    var seq = KEYS[event.key];
    if (seq) return event.altKey ? "\x1b" + seq : seq;
    if (Array.from(event.key).length !== 1) return null;
    var key = event.key;
    if (event.ctrlKey) {
      var code = key.toUpperCase().charCodeAt(0);
      if (code >= 64 && code <= 95) key = String.fromCharCode(code - 64);
      else if (key === " ") key = "\x00";
      else return null;
    }
    return event.altKey ? "\x1b" + key : key;
  }
  document.addEventListener("keydown", function (event) {
    if (!run || !screen.active || event.metaKey || event.isComposing || event.keyCode === 229) return;
    if (event.target !== keyInput && event.target.closest && event.target.closest("button, a, input")) return;
    var seq = keySequence(event);
    if (seq === null) return;
    event.preventDefault();
    send(seq);
  });
  // Soft keyboards type into a hidden field: text arrives as input events, not key codes.
  keyInput.addEventListener("beforeinput", function (event) {
    if (!run || event.isComposing) return;
    var type = event.inputType;
    if (type === "insertText" && event.data) send(event.data);
    else if (type === "insertLineBreak" || type === "insertParagraph") send("\r");
    else if (type === "deleteContentBackward") send("\x7f");
    else if (type === "deleteContentForward") send("\x1b[3~");
    else return;
    event.preventDefault();
  });
  // Keyboards that compose words (Gboard) would send nothing until a word ends: each change
  // of the composition is sent at once, as typed characters and backspaces.
  var composed = "";
  function syncComposition(text) {
    var same = 0;
    while (same < composed.length && same < text.length && composed.charAt(same) === text.charAt(same)) same++;
    var out = new Array(composed.length - same + 1).join("\x7f") + text.slice(same);
    composed = text;
    if (out) send(out);
  }
  keyInput.addEventListener("compositionstart", function () { composed = ""; });
  keyInput.addEventListener("compositionend", function (event) {
    syncComposition(event.data || "");
    composed = "";
    keyInput.value = "";
  });
  keyInput.addEventListener("input", function (event) {
    if (event.isComposing || event.inputType === "insertCompositionText") syncComposition(event.data || "");
    else keyInput.value = "";
  });

  // The key bar: keys that phone keyboards lack. Buttons do not take focus, so the keyboard stays open.
  keyBar.addEventListener("pointerdown", function (event) {
    var button = event.target.closest("button");
    if (!button) return;
    event.preventDefault();
    if (button.dataset.key === "keyboard") {
      if (document.activeElement === keyInput) keyInput.blur(); else keyInput.focus({ preventScroll: true });
      return;
    }
    send(button.dataset.key.replace(/\\e/g, "\x1b").replace(/\\r/g, "\r").replace(/\\t/g, "\t"));
  });

  // Taps and clicks on the grid: mouse reports when the program asked for them.
  function cellAt(event) {
    var box = gridEl.getBoundingClientRect();
    return {
      col: Math.max(1, Math.min(screen.cols, Math.floor((event.clientX - box.left) / screen.cellW) + 1)),
      row: Math.max(1, Math.min(screen.rows, Math.floor((event.clientY - box.top) / screen.cellH) + 1)),
    };
  }
  function mouseReport(button, cell, press) {
    if (screen.sgrMouse) return "\x1b[<" + button + ";" + cell.col + ";" + cell.row + (press ? "M" : "m");
    if (cell.col > 223 || cell.row > 223) return "";
    return "\x1b[M" + String.fromCharCode(32 + (press ? button : 3), 32 + cell.col, 32 + cell.row);
  }
  gridEl.addEventListener("pointerdown", function (event) {
    if (!run || !screen.active) return;
    if (!screen.mouse) {
      if (event.pointerType !== "mouse") keyInput.focus({ preventScroll: true });
      return;
    }
    event.preventDefault();
    send(mouseReport(event.button === 2 ? 2 : event.button === 1 ? 1 : 0, cellAt(event), true));
  });
  gridEl.addEventListener("pointerup", function (event) {
    if (!run || !screen.active || !screen.mouse) return;
    event.preventDefault();
    send(mouseReport(event.button === 2 ? 2 : event.button === 1 ? 1 : 0, cellAt(event), false));
  });
  gridEl.addEventListener("contextmenu", function (event) { if (run && screen.mouse) event.preventDefault(); });
  gridEl.addEventListener("wheel", function (event) {
    if (!run || !screen.active || !screen.mouse || !event.deltaY) return;
    event.preventDefault();
    send(mouseReport(event.deltaY < 0 ? 64 : 65, cellAt(event), true));
  }, { passive: false });

  if (typeof WebAssembly !== "object") {
    setStatus("Unsupported", "error");
    term.reset();
    term.write("This browser does not support WebAssembly.\n", "err");
  } else {
    start();
  }
})();
