(() => {
  const host = window.chrome?.webview;
  const send = (action, details = {}) => host?.postMessage({ action, ...details });

  const root = document.getElementById("panel-host");
  const divaWindow = document.getElementById("diva-window");
  const dragHandle = document.getElementById("drag-handle");
  const switcher = document.getElementById("panel-switcher");
  const tabs = [...switcher.querySelectorAll("[data-panel-tab]")];
  const prevTabBtn = document.getElementById("tab-prev");
  const nextTabBtn = document.getElementById("tab-next");
  const unsavedBadge = document.getElementById("unsaved-badge");
  const footerStatus = document.getElementById("footer-status");
  const ribbonModeText = document.getElementById("ribbon-mode-text");
  const opacityInput = document.getElementById("opacity-input");
  const opacityFill = document.getElementById("opacity-fill");
  const opacityThumb = document.getElementById("opacity-thumb");
  const opacityVal = document.getElementById("opacity-val");
  const pinInput = document.getElementById("pin-input");
  const reloadBtn = document.getElementById("btn-reload");
  const saveBtn = document.getElementById("btn-save");
  const reduced = matchMedia("(prefers-reduced-motion: reduce)");

  const PANEL_TITLES = {
    neural: "神经渲染",
    physics: "物理设置",
    color: "调色",
  };

  const panels = {};
  let current;
  let runtimeLive = false;

  if (!host) {
    document.body.classList.add("standalone-preview");
  }

  /* ==================== OPACITY (SHARED + PERSISTED) ==================== */
  let opacity = 85;
  try {
    const raw = localStorage.getItem("panel-opacity");
    if (raw !== null) {
      const saved = Number(raw);
      if (Number.isFinite(saved) && saved >= 0 && saved <= 100) {
        opacity = Math.round(saved);
      }
    }
  } catch { /* Custom or read-only WebView profiles still keep session opacity. */ }

  function applyOpacity(value) {
    const min = Number(opacityInput.min);
    const max = Number(opacityInput.max);
    const clamped = Math.min(max, Math.max(min, Math.round(value)));
    opacity = clamped;
    opacityInput.value = String(clamped);
    const pct = ((clamped - min) / (max - min)) * 100;
    opacityFill.style.width = pct + "%";
    opacityThumb.style.left = pct + "%";
    opacityVal.textContent = clamped + "%";
    const alpha = Math.min(1, Math.max(0.28, (clamped + 3) / 100));
    document.documentElement.style.setProperty("--panel-alpha", alpha.toFixed(2));
  }

  applyOpacity(opacity);
  opacityInput.addEventListener("input", () => applyOpacity(Number(opacityInput.value)));
  opacityInput.addEventListener("change", () => {
    try { localStorage.setItem("panel-opacity", String(opacity)); } catch { /* Session-only fallback. */ }
  });

  /* ==================== WINDOW CHROME & HEADER CONTROLS ==================== */
  pinInput.addEventListener("change", () => send("pin", { enabled: pinInput.checked }));

  dragHandle.addEventListener("pointerdown", event => {
    if (event.button === 0 && !event.target.closest("button")) {
      send("drag");
    }
  });

  for (const btn of document.querySelectorAll("[data-window-hide]")) {
    btn.addEventListener("click", () => send("hide"));
  }

  /* ==================== HELPER FACTORIES ==================== */
  function createCheckboxControl(input, onChange, rowForAvailability) {
    if (onChange) input.addEventListener("change", onChange);
    const field = {
      input,
      read: () => (input.checked ? 1 : 0),
      write: value => {
        input.checked = value === 1;
        onChange?.();
      },
      setDisabled: disabled => { input.disabled = disabled; },
    };
    if (rowForAvailability) {
      Object.defineProperty(field, "available", { get: () => !rowForAvailability.hidden });
      field.setAvailable = available => { rowForAvailability.hidden = !available; };
    }
    return field;
  }

  function createGaugeControl(panelRoot, key, spec, onChange) {
    const {
      min = 0,
      max = 100,
      step = 1,
      initial = 0,
      neutral = min < 0 && max > 0 ? 0 : min,
      bipolar = false,
      unit = "%",
      format,
      lockBase,
      resetValue,
    } = spec;

    const wrap = panelRoot.querySelector(`[data-gauge="${key}"]`);
    const input = wrap.querySelector("input[type='range']");
    const fill = wrap.querySelector(".gauge-fill");
    const thumb = wrap.querySelector(".gauge-thumb");
    const readout = panelRoot.querySelector(`[data-readout="${key}"]`);
    const readoutSpan = readout?.querySelector("span") || readout;
    const row = panelRoot.querySelector(`[data-slider-row="${key}"]`);
    const lockNote = lockBase !== undefined ? panelRoot.querySelector(`[data-locknote="${key}"]`) : null;
    const snapButtons = [...panelRoot.querySelectorAll(`[data-snap-control="${key}"]`)];

    input.min = String(min);
    input.max = String(max);
    input.step = String(step);
    input.value = String(initial);

    let inheritedValue;
    const span = max - min;
    const neutralPct = ((neutral - min) / span) * 100;

    function formatValue(val) {
      if (inheritedValue === val) return `继承 · ${val}${unit}`;
      if (format) return format(val);
      if (bipolar && val > 0) return `+${val}${unit}`;
      return `${val}${unit}`;
    }

    function refresh() {
      const val = Math.round(Number(input.value));
      const pct = ((val - min) / span) * 100;
      thumb.style.left = pct + "%";

      if (bipolar) {
        const isNeg = val < neutral;
        const isZero = val === neutral;
        fill.style.left = Math.min(neutralPct, pct) + "%";
        fill.style.width = Math.abs(pct - neutralPct) + "%";
        fill.classList.toggle("neg", isNeg);
        thumb.classList.toggle("neg", isNeg);
        readout?.classList.toggle("is-neg", isNeg);
        readout?.classList.toggle("is-zero", isZero);
        if (row) {
          row.classList.toggle("magenta-focus", isNeg);
          row.classList.toggle("is-neg-cell", isNeg);
        }
      } else if (key === "Temperature") {
        const isWarm = val > neutral;
        const isCool = val < neutral;
        const isZero = val === neutral;
        fill.style.left = Math.min(neutralPct, pct) + "%";
        fill.style.width = Math.abs(pct - neutralPct) + "%";
        fill.classList.toggle("warm", isWarm);
        fill.classList.toggle("cool", isCool);
        thumb.classList.toggle("warm", isWarm);
        readout?.classList.toggle("is-zero", isZero);
      } else {
        fill.style.left = "0%";
        fill.style.width = pct + "%";
      }

      if (readoutSpan) {
        readoutSpan.textContent = formatValue(val);
      }
      if (readout) {
        readout.classList.toggle("is-inherited", inheritedValue === val);
      }
      if (lockNote) {
        lockNote.style.opacity = val === lockBase && inheritedValue !== val ? "1" : "0.28";
      }
    }

    input.addEventListener("input", () => {
      refresh();
      onChange?.();
    });

    input.addEventListener("dblclick", () => {
      if (input.disabled || resetValue === undefined) return;
      if (Number(input.value) !== resetValue) {
        input.value = String(resetValue);
        refresh();
        onChange?.();
      }
    });

    for (const btn of snapButtons) {
      btn.addEventListener("click", () => {
        if (input.disabled) return;
        const val = Number(btn.dataset.snapVal);
        if (Number(input.value) !== val) {
          input.value = String(val);
          refresh();
          onChange?.();
        }
      });
    }

    refresh();

    return {
      input,
      read: () => Math.round(Number(input.value)),
      write: number => {
        input.value = String(Math.round(number));
        refresh();
      },
      setInherited: value => {
        inheritedValue = value;
        refresh();
      },
      setDisabled: disabled => {
        input.disabled = disabled;
        for (const btn of snapButtons) btn.disabled = disabled;
      },
    };
  }

  function makeChoice(row, attribute, initial, onChange) {
    const options = [...row.querySelectorAll("button")];
    let currentValue = initial;
    const optionValue = option => Number(option.dataset[attribute]);
    function write(value) {
      currentValue = Math.round(Number(value));
      for (const option of options) {
        option.setAttribute("aria-pressed", String(optionValue(option) === currentValue));
      }
    }
    for (const option of options) {
      option.addEventListener("click", () => {
        if (option.disabled) return;
        write(optionValue(option));
        onChange?.();
      });
    }
    write(initial);
    return {
      read: () => currentValue,
      write,
      get available() { return !row.hidden; },
      setAvailable(value) { row.hidden = !value; },
      setDisabled(value) { for (const option of options) option.disabled = value; },
    };
  }

  /* ==================== NEURAL SHORTCUT DRAWER ==================== */
  function registerShortcuts(panelRoot, controls, onChange) {
    const trigger = panelRoot.querySelector("[data-nr-shortcuts]");
    const section = panelRoot.querySelector("#nr-shortcuts");
    const modeRow = section.querySelector("#nr-shortcut-mode");
    const bindings = section.querySelector(".nr-key-bindings");
    const choices = section.querySelector(".nr-key-choices");
    const mode = makeChoice(modeRow, "keyMode", 1, () => {
      refresh();
      onChange?.();
    });
    controls.ShortcutMode = mode;

    const names = ["KeyDLAA", "KeyMotion", "KeyReset", "KeyNR"];
    const labels = ["DLAA", "运动矢量", "重置历史", "神经渲染"];
    let selected;
    let isDisabled = false;
    const keys = [];

    function refresh() {
      trigger.hidden = !mode.available;
      if (!mode.available) {
        section.hidden = true;
        trigger.setAttribute("aria-expanded", "false");
      }
      bindings.hidden = mode.read() === 0;
      if (bindings.hidden || isDisabled) selected = undefined;
      for (const button of bindings.children) {
        button.setAttribute("aria-pressed", String(button.dataset.keySetting === selected));
      }
      choices.hidden = bindings.hidden || !selected || isDisabled;
      for (const [key, button] of keys) {
        button.disabled = isDisabled || names.some(name => name !== selected && controls[name].read() === key);
      }
      reportHeight();
    }

    for (const [index, name] of names.entries()) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = "nr-key-bind-btn";
      button.dataset.keySetting = name;
      const text = document.createElement("span");
      text.textContent = labels[index];
      const value = document.createElement("output");
      let key = index + 4;
      value.textContent = "F" + key;
      button.append(text, value);
      button.addEventListener("click", () => {
        if (button.disabled) return;
        selected = selected === name ? undefined : name;
        refresh();
      });
      bindings.append(button);
      controls[name] = {
        get available() { return mode.available; },
        read: () => key,
        write: next => {
          key = Math.round(Number(next));
          value.textContent = "F" + key;
        },
        setDisabled: disabled => {
          isDisabled = disabled;
          button.disabled = disabled;
        },
      };
    }

    for (let key = 1; key <= 12; ++key) {
      if (key === 8) continue;
      const button = document.createElement("button");
      button.type = "button";
      button.className = "nr-key-choice-btn";
      button.textContent = "F" + key;
      button.addEventListener("click", () => {
        if (button.disabled || !selected) return;
        controls[selected].write(key);
        selected = undefined;
        refresh();
        onChange?.();
      });
      keys.push([key, button]);
      choices.append(button);
    }

    trigger.addEventListener("click", () => {
      section.hidden = !section.hidden;
      trigger.setAttribute("aria-expanded", String(!section.hidden));
      reportHeight();
    });

    return refresh;
  }

  /* ==================== COLOR CONTROLS (BASIC + RGB 3-WAY) ==================== */
  const COLOR_BASICS = [
    { key: "Mix", label: "混合强度", min: 0, max: 100, initial: 100, spanFull: true, format: v => `${v}%` },
    { key: "Exposure", label: "曝光", min: -500, max: 500, initial: 0, bipolar: true, format: v => (v > 0 ? `+${(v / 100).toFixed(2)} EV` : `${(v / 100).toFixed(2)} EV`) },
    { key: "Temperature", label: "色温", min: 2000, max: 12000, step: 50, initial: 6500, neutral: 6500, format: v => `${v} K` },
    { key: "Tint", label: "色调偏移", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Contrast", label: "对比度", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Gamma", label: "中间调亮度", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Highlights", label: "高光", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Shadows", label: "阴影", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Whites", label: "白色色阶", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Blacks", label: "黑色色阶", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Vibrance", label: "自然饱和度", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Saturation", label: "饱和度", min: -100, max: 100, initial: 0, bipolar: true },
    { key: "Hue", label: "色相", min: -180, max: 180, initial: 0, bipolar: true, unit: "°" },
  ];

  const RGB_GROUPS = [
    { num: "1", key: "Lift", title: "暗部" },
    { num: "2", key: "Gamma", title: "中间调" },
    { num: "3", key: "Gain", title: "亮部" },
  ];

  const RGB_CHANNELS = [
    { key: "Red", short: "红" },
    { key: "Green", short: "绿" },
    { key: "Blue", short: "蓝" },
  ];

  function buildColorGaugeDom({ key, label, ariaLabel, min, max, step = 1, initial = 0, neutral, bipolar = false }) {
    const hasCenterTick = bipolar || key === "Temperature";
    const neutralPct = neutral !== undefined ? ((neutral - min) / (max - min)) * 100 : 50;

    const top = document.createElement("div");
    top.className = "color-cell-top";

    const labelEl = document.createElement("span");
    labelEl.className = "color-cell-label";
    const dot = document.createElement("i");
    dot.className = "color-cell-dot";
    dot.setAttribute("aria-hidden", "true");
    const text = document.createElement("span");
    text.textContent = label;
    labelEl.append(dot, text);

    const readout = document.createElement("output");
    readout.className = "arcade-readout";
    readout.dataset.readout = key;
    const readoutSpan = document.createElement("span");
    readout.append(readoutSpan);
    top.append(labelEl, readout);

    const gauge = document.createElement("div");
    gauge.className = "gauge-wrap";
    gauge.dataset.gauge = key;
    gauge.title = "双击恢复默认";

    const track = document.createElement("div");
    track.className = "gauge-track";
    const ticks = document.createElement("div");
    ticks.className = "gauge-ticks";
    const fill = document.createElement("div");
    fill.className = "gauge-fill";
    track.append(ticks, fill);
    if (hasCenterTick) {
      const zero = document.createElement("div");
      zero.className = "gauge-zero-tick";
      if (key === "Temperature") zero.style.left = neutralPct + "%";
      track.append(zero);
    }

    const thumb = document.createElement("div");
    thumb.className = "gauge-thumb";

    const input = document.createElement("input");
    input.type = "range";
    input.min = String(min);
    input.max = String(max);
    input.step = String(step);
    input.value = String(initial);
    input.dataset.control = key;
    input.setAttribute("aria-label", ariaLabel || label);

    gauge.append(track, thumb, input);
    return { top, gauge };
  }

  function registerColorControls(panelRoot, controls, onChange) {
    const defaults = {};
    const basicPage = panelRoot.querySelector('[data-color-page="basic"]');
    const rgbPage = panelRoot.querySelector('[data-color-page="rgb"]');

    for (const spec of COLOR_BASICS) {
      const cell = document.createElement("div");
      cell.className = spec.spanFull ? "color-cell span-full" : "color-cell";
      cell.dataset.sliderRow = spec.key;
      cell.dataset.colorKey = spec.key;

      const inner = document.createElement("div");
      inner.className = "color-cell-inner";
      const { top, gauge } = buildColorGaugeDom({
        key: spec.key,
        label: spec.label,
        min: spec.min,
        max: spec.max,
        step: spec.step || 1,
        initial: spec.initial,
        neutral: spec.neutral,
        bipolar: Boolean(spec.bipolar),
      });
      inner.append(top, gauge);
      cell.append(inner);
      basicPage.append(cell);

      defaults[spec.key] = spec.initial;
      controls[spec.key] = createGaugeControl(panelRoot, spec.key, {
        ...spec,
        resetValue: spec.initial,
      }, onChange);
    }

    for (const group of RGB_GROUPS) {
      const section = document.createElement("div");
      section.className = "rgb-group";

      const header = document.createElement("div");
      header.className = "group-header-row";
      const diamond = document.createElement("div");
      diamond.className = "diva-diamond-num";
      diamond.setAttribute("aria-hidden", "true");
      const numSpan = document.createElement("span");
      numSpan.textContent = group.num;
      diamond.append(numSpan);

      const ribbon = document.createElement("div");
      ribbon.className = "group-ribbon";
      const ribbonText = document.createElement("span");
      ribbonText.className = "group-ribbon-text";
      ribbonText.textContent = group.title;
      ribbon.append(ribbonText);
      header.append(diamond, ribbon);

      const card = document.createElement("div");
      card.className = "group-card";
      const cardInner = document.createElement("div");
      cardInner.className = "group-card-inner rgb-group-grid";
      card.append(cardInner);
      section.append(header, card);
      rgbPage.append(section);

      for (const ch of RGB_CHANNELS) {
        const key = group.key + ch.key;
        const cell = document.createElement("div");
        cell.className = "rgb-channel-cell";
        cell.dataset.sliderRow = key;
        cell.dataset.channel = ch.key;

        const { top, gauge } = buildColorGaugeDom({
          key,
          label: ch.short,
          ariaLabel: group.title + ch.short,
          min: -100,
          max: 100,
          step: 1,
          initial: 0,
          bipolar: true,
        });
        cell.append(top, gauge);
        cardInner.append(cell);

        defaults[key] = 0;
        controls[key] = createGaugeControl(panelRoot, key, {
          min: -100,
          max: 100,
          step: 1,
          initial: 0,
          bipolar: true,
          resetValue: 0,
        }, onChange);
      }
    }

    const colorTabs = [...panelRoot.querySelectorAll("[data-color-tab]")];
    const pages = [basicPage, rgbPage];
    for (const tab of colorTabs) {
      tab.addEventListener("click", () => {
        for (const page of pages) {
          page.hidden = page.dataset.colorPage !== tab.dataset.colorTab;
        }
        for (const item of colorTabs) {
          item.setAttribute("aria-pressed", String(item === tab));
        }
        reportHeight();
      });
    }

    return () => {
      for (const [key, val] of Object.entries(defaults)) {
        controls[key].write(val);
      }
    };
  }

  /* ==================== SHARED CHROME SYNC ==================== */
  const ACTION_META = {
    load: { button: reloadBtn, caption: reloadBtn.querySelector("span"), label: "重新读取" },
    save: { button: saveBtn, caption: saveBtn.querySelector("span"), label: "应用并保存" },
  };

  function isPanelDirty(panelState) {
    if (!panelState || !panelState.savedValues) return false;
    for (const [key, field] of Object.entries(panelState.controls)) {
      if (field.available === false) continue;
      if (Object.hasOwn(panelState.savedValues, key) && field.read() !== panelState.savedValues[key]) {
        return true;
      }
    }
    return false;
  }

  function syncChrome() {
    const active = panels[current];
    if (!active) return;

    ribbonModeText.textContent = PANEL_TITLES[current] || "";
    footerStatus.textContent = active.note || "保存后，切回游戏查看效果。";
    if (active.tone) footerStatus.dataset.tone = active.tone;
    else delete footerStatus.dataset.tone;

    unsavedBadge.hidden = !isPanelDirty(active);

    for (const [operation, entry] of Object.entries(ACTION_META)) {
      if (active.pending === operation) {
        entry.button.dataset.panelActionState = "pending";
        entry.caption.textContent = operation === "save" ? "正在保存" : "正在读取";
      } else if (active.feedback && active.feedback.operation === operation) {
        entry.button.dataset.panelActionState = active.feedback.state;
        entry.caption.textContent = active.feedback.text;
      } else {
        delete entry.button.dataset.panelActionState;
        entry.caption.textContent = entry.label;
      }
    }

    reloadBtn.disabled = Boolean(active.pending);
    saveBtn.disabled = Boolean(active.pending) || !active.editable;
  }

  function triggerSaveFlash() {
    if (reduced.matches) return;
    divaWindow.classList.remove("flash-save");
    void divaWindow.offsetWidth;
    divaWindow.classList.add("flash-save");
  }

  /* ==================== PANEL REGISTRATION ==================== */
  function registerPanel(name) {
    const panelRoot = document.querySelector(`[data-f-panel="${name}"]`);
    const controls = {};
    let refreshShortcuts;
    let resetColor;

    let comparing = false;
    let previewTimer;
    let resetFeedbackTimer;

    const state = {
      name,
      root: panelRoot,
      controls,
      installed: false,
      editable: false,
      note: "保存后，切回游戏查看效果。",
      tone: "",
      pending: null,
      feedback: null,
      savedValues: {},
      sentValues: null,
      preview: () => {},
      endPreview: () => {},
      setLive: () => {},
      apply: () => {},
      request: () => {},
    };

    const onControlEdit = () => {
      syncVisualStates();
      if (current === name) syncChrome();
      if (name === "color") state.preview();
    };

    function syncVisualStates() {
      if (name === "neural") {
        const nrOn = controls.NeuralRendering.read() === 1;
        for (const el of panelRoot.querySelectorAll(".neural-child")) {
          el.classList.toggle("dimmed", !nrOn);
        }
      } else if (name === "physics") {
        const modeOn = controls.Mode.read() === 1;
        const hairOn = controls.HairEnabled.read() === 1;
        const hairInterpOn = controls.HairInterpolation.read() === 1;
        const clothingOn = controls.ClothingEnabled.read() === 1;
        for (const el of panelRoot.querySelectorAll(".physics-child")) {
          el.classList.toggle("dimmed", !modeOn);
        }
        for (const el of panelRoot.querySelectorAll(".hair-sub")) {
          el.classList.toggle("dimmed", !hairOn);
        }
        const smoothRow = panelRoot.querySelector("[data-hair-smooth-row]");
        if (smoothRow) {
          smoothRow.classList.toggle("dimmed", !hairOn || !hairInterpOn);
        }
        for (const el of panelRoot.querySelectorAll(".clothing-sub")) {
          el.classList.toggle("dimmed", !clothingOn);
        }
        controls.HairSmoothing.setDisabled(!state.editable || !hairInterpOn);
      } else if (name === "color") {
        const colorOn = controls.Enabled.read() === 1;
        for (const el of panelRoot.querySelectorAll(".color-child")) {
          el.classList.toggle("dimmed", !colorOn);
        }
      }
    }

    if (name === "neural") {
      const dlaaRow = panelRoot.querySelector("[data-dlaa-toggle]");
      controls.Enable = createCheckboxControl(
        panelRoot.querySelector('[data-control="Enable"]'),
        onControlEdit,
        dlaaRow
      );
      controls.NeuralRendering = createCheckboxControl(
        panelRoot.querySelector('[data-control="NeuralRendering"]'),
        onControlEdit
      );
      controls.NeuralResolutionScale = makeChoice(
        panelRoot.querySelector("#nr-resolution"),
        "nrScale",
        100,
        onControlEdit
      );
      controls.NeuralStyle = makeChoice(
        panelRoot.querySelector("#nr-style"),
        "nrStyle",
        2,
        onControlEdit
      );
      refreshShortcuts = registerShortcuts(panelRoot, controls, onControlEdit);

      controls.NeuralIntensity = createGaugeControl(panelRoot, "NeuralIntensity", { initial: 65 }, onControlEdit);
      controls.NeuralLocalTone = createGaugeControl(panelRoot, "NeuralLocalTone", { initial: 85 }, onControlEdit);
      controls.NeuralLocalStructure = createGaugeControl(panelRoot, "NeuralLocalStructure", { initial: 75 }, onControlEdit);
      controls.NeuralSkinStructure = createGaugeControl(panelRoot, "NeuralSkinStructure", {
        min: -100,
        max: 100,
        initial: -25,
        bipolar: true,
        resetValue: 0,
      }, onControlEdit);
    } else if (name === "physics") {
      for (const key of ["Mode", "HairEnabled", "HairInterpolation", "HairSmoothing", "ClothingEnabled", "ClothingInterpolation"]) {
        controls[key] = createCheckboxControl(
          panelRoot.querySelector(`[data-control="${key}"]`),
          onControlEdit
        );
      }
      controls.HairHz = createGaugeControl(panelRoot, "HairHz", {
        min: 20,
        max: 60,
        initial: 30,
        unit: " Hz",
        lockBase: 30,
        resetValue: 30,
      }, onControlEdit);
      controls.ClothingHz = createGaugeControl(panelRoot, "ClothingHz", {
        min: 20,
        max: 60,
        initial: 30,
        unit: " Hz",
        lockBase: 30,
        resetValue: 30,
      }, onControlEdit);
    } else if (name === "color") {
      controls.Enabled = createCheckboxControl(
        panelRoot.querySelector('[data-control="Enabled"]'),
        onControlEdit
      );
      resetColor = registerColorControls(panelRoot, controls, onControlEdit);
    }

    const readValues = () => Object.fromEntries(
      Object.entries(controls)
        .filter(([, field]) => field.available !== false)
        .map(([key, field]) => [key, field.read()])
    );

    const compareBtn = panelRoot.querySelector("[data-color-compare]");
    const resetBtn = panelRoot.querySelector("[data-color-reset]");

    function sendPreview() {
      clearTimeout(previewTimer);
      previewTimer = undefined;
      if (compareBtn && current === "color" && runtimeLive && state.editable) {
        send("preview", { mode: comparing ? 2 : 1, values: comparing ? undefined : readValues() });
      }
    }

    state.preview = () => {
      if (compareBtn && previewTimer === undefined) {
        previewTimer = setTimeout(sendPreview, 16);
      }
    };

    function setCompareState(active) {
      comparing = active;
      compareBtn?.setAttribute("aria-pressed", String(active));
    }

    state.endPreview = () => {
      clearTimeout(previewTimer);
      previewTimer = undefined;
      setCompareState(false);
      if (compareBtn) send("preview", { mode: 0 });
    };

    state.setLive = live => {
      if (compareBtn) compareBtn.hidden = !live;
    };

    if (compareBtn) {
      const hold = () => {
        if (compareBtn.disabled) return;
        setCompareState(true);
        sendPreview();
      };
      const release = () => {
        if (!comparing) return;
        setCompareState(false);
        sendPreview();
      };
      compareBtn.addEventListener("pointerdown", event => {
        if (event.button !== 0 || compareBtn.disabled) return;
        if (event.isTrusted) compareBtn.setPointerCapture(event.pointerId);
        hold();
      });
      for (const type of ["pointerup", "pointercancel", "lostpointercapture", "blur"]) {
        compareBtn.addEventListener(type, release);
      }
      compareBtn.addEventListener("keydown", event => {
        if (event.key === " " || event.key === "Enter") {
          event.preventDefault();
          hold();
        }
      });
      compareBtn.addEventListener("keyup", event => {
        if (event.key === " " || event.key === "Enter") release();
      });
      resetBtn.addEventListener("click", () => {
        if (resetBtn.disabled) return;
        resetColor();
        state.note = "已恢复默认值。";
        state.tone = "";
        syncChrome();
        state.preview();
      });
    }

    state.request = operation => {
      if (state.pending || (operation === "save" && !state.editable)) return;
      const values = operation === "save" ? readValues() : undefined;

      clearTimeout(resetFeedbackTimer);
      state.feedback = null;
      state.pending = operation;
      state.sentValues = values;
      syncChrome();

      if (host) {
        send(operation, { panel: name, values });
      } else {
        // Standalone browser mock round-trip for offline UI verification.
        setTimeout(() => {
          if (operation === "save") {
            receive({
              action: "state",
              panel: name,
              operation: "save",
              ok: true,
              editable: state.editable,
              values: null,
              inherited: null,
              note: "已保存。切回游戏查看效果。",
            });
          } else {
            receive({
              action: "state",
              panel: name,
              operation: "load",
              ok: true,
              editable: state.editable,
              values: { ...state.savedValues },
              inherited: name === "physics" ? ["HairHz", "ClothingHz"] : null,
              note: "已重新读取保存的配置。",
            });
          }
        }, 160);
      }
    };

    state.apply = (packet, preserveEdits = false) => {
      state.editable = Boolean(packet.editable);
      if (resetBtn) resetBtn.disabled = !state.editable;
      if (compareBtn) compareBtn.disabled = !state.editable;

      for (const [key, field] of Object.entries(controls)) {
        if (field.setAvailable && packet.values) {
          field.setAvailable(Object.hasOwn(packet.values, key));
        }
        field.setDisabled(!state.editable);
        if (packet.values && Object.hasOwn(packet.values, key)) {
          if (!preserveEdits || !Object.hasOwn(state.savedValues, key) || field.read() === state.savedValues[key]) {
            field.write(packet.values[key]);
          }
          field.setInherited?.(packet.inherited?.includes(key) ? packet.values[key] : undefined);
        }
      }

      if (packet.values) {
        state.savedValues = { ...packet.values };
      }
      if (packet.operation === "save" && packet.ok && state.sentValues) {
        if (name === "physics") {
          for (const key of ["HairHz", "ClothingHz"]) {
            if (state.sentValues[key] !== state.savedValues[key]) {
              controls[key]?.setInherited(undefined);
            }
          }
        }
        state.savedValues = { ...state.sentValues };
      }

      if (packet.operation === state.pending) {
        state.pending = null;
      }

      refreshShortcuts?.();
      syncVisualStates();

      if (packet.note !== undefined) {
        state.note = packet.note;
      }
      state.tone = packet.operation ? (packet.ok ? "success" : "error") : "";

      if (packet.operation && ACTION_META[packet.operation]) {
        clearTimeout(resetFeedbackTimer);
        state.feedback = {
          operation: packet.operation,
          state: packet.ok ? "success" : "error",
          text: packet.ok
            ? (packet.operation === "save" ? "✓ 已保存" : "✓ 已读取")
            : (packet.operation === "save" ? "保存失败" : "读取失败"),
        };

        if (current === name) {
          if (packet.operation === "save" && packet.ok) triggerSaveFlash();
          if (!reduced.matches) {
            ACTION_META[packet.operation].button.animate(
              [{ transform: "skewX(-14deg) translateY(2px)" }, { transform: "skewX(-14deg) translateY(0)" }],
              { duration: 130 }
            );
          }
        }

        resetFeedbackTimer = setTimeout(() => {
          state.feedback = null;
          if (state.tone === "success") state.tone = "";
          if (current === name) syncChrome();
        }, 2000);
      }

      if (current === name) {
        syncChrome();
        if (packet.values || (packet.operation === "save" && packet.ok)) {
          state.preview();
        }
      }
      reportHeight();
    };

    panels[name] = state;
    return state;
  }

  /* ==================== TAB NAVIGATION, BOUNDS & ANIMATION ==================== */
  reloadBtn.addEventListener("click", () => panels[current]?.request("load"));
  saveBtn.addEventListener("click", () => panels[current]?.request("save"));

  let windowAnim;
  function playWindowEnter() {
    windowAnim?.cancel();
    divaWindow.classList.remove("window-boot");
    if (reduced.matches) return;
    windowAnim = divaWindow.animate(
      [
        { opacity: 0, transform: "translateX(-34px) scale(0.975)" },
        { opacity: 1, transform: "translateX(0) scale(1)" },
      ],
      { duration: 340, easing: "cubic-bezier(0.22, 1, 0.36, 1)", fill: "backwards" }
    );
    triggerSaveFlash();
  }

  const playTab = () => {
    if (!current || reduced.matches) return;
    panels[current].root.animate(
      [{ transform: "translateX(10px)", opacity: 0 }, { transform: "translateX(0)", opacity: 1 }],
      { duration: 180, easing: "cubic-bezier(0.22, 1, 0.36, 1)" }
    );
  };

  let lastHeight = 0;
  function reportHeight() {
    const height = Math.ceil(root.getBoundingClientRect().height);
    if (height > 0 && height !== lastHeight) {
      lastHeight = height;
      send("bounds", { height });
    }
  }

  function installedOrder() {
    return tabs.filter(tab => !tab.hidden).map(tab => tab.dataset.panelTab);
  }

  function show(name, animateTab = true) {
    let target = name;
    if (!panels[target] || !panels[target].installed) {
      target = installedOrder()[0];
    }
    if (!target) return;

    if (current && current !== target) {
      panels[current].endPreview();
    }
    current = target;
    for (const [key, panel] of Object.entries(panels)) {
      panel.root.hidden = key !== target;
    }
    for (const tab of tabs) {
      tab.setAttribute("aria-selected", String(tab.dataset.panelTab === target));
    }
    syncChrome();
    send("pin", { enabled: pinInput.checked });
    reportHeight();
    if (animateTab) playTab();
    panels[target].preview();
  }

  function cycleTab(delta) {
    const list = installedOrder();
    if (list.length < 2) return;
    const idx = Math.max(0, list.indexOf(current));
    const next = list[(idx + delta + list.length) % list.length];
    show(next);
  }

  for (const tab of tabs) {
    tab.addEventListener("click", () => show(tab.dataset.panelTab));
  }
  prevTabBtn.addEventListener("click", () => cycleTab(-1));
  nextTabBtn.addEventListener("click", () => cycleTab(1));
  switcher.addEventListener("wheel", event => {
    if (event.deltaY === 0) return;
    event.preventDefault();
    cycleTab(event.deltaY > 0 ? 1 : -1);
  }, { passive: false });

  addEventListener("keydown", event => {
    if (event.key === "Escape") {
      event.preventDefault();
      send("hide");
      return;
    }
    if (!event.ctrlKey || event.altKey || event.metaKey) return;
    if (event.code === "BracketLeft" || event.key === "[") {
      event.preventDefault();
      cycleTab(-1);
    } else if (event.code === "BracketRight" || event.key === "]") {
      event.preventDefault();
      cycleTab(1);
    }
  });

  registerPanel("neural");
  registerPanel("physics");
  registerPanel("color");

  new ResizeObserver(reportHeight).observe(root);

  /* ==================== HOST -> UI MESSAGE RECEIVER ==================== */
  function receive(packet) {
    if (!packet || typeof packet !== "object") return;

    if (packet.action === "start") {
      for (const record of packet.panels || []) {
        if (!panels[record.panel]) continue;
        panels[record.panel].installed = Boolean(record.installed);
        panels[record.panel].apply(record);
      }
      for (const tab of tabs) {
        tab.hidden = !panels[tab.dataset.panelTab].installed;
      }
      switcher.hidden = installedOrder().length < 2;
      show(packet.active, false);
      if (!packet.hidden) {
        requestAnimationFrame(playWindowEnter);
      }
    } else if (packet.action === "state" && panels[packet.panel]) {
      panels[packet.panel].apply(packet);
    } else if (packet.action === "hidden") {
      windowAnim?.cancel();
      if (!reduced.matches) divaWindow.classList.add("window-boot");
    } else if (packet.action === "shown") {
      for (const record of packet.panels || []) {
        panels[record.panel]?.apply(record, true);
      }
      reportHeight();
      playWindowEnter();
      panels[current]?.preview();
    } else if (packet.action === "cycleTab") {
      cycleTab(Number(packet.delta) || 1);
    } else if (packet.action === "runtime") {
      const status = document.querySelector("[data-nr-runtime]");
      const dot = document.querySelector("[data-nr-runtime-dot]");
      if (status) {
        status.textContent = packet.note;
        status.dataset.active = String(packet.code === 8);
      }
      if (dot) {
        dot.dataset.active = String(packet.code === 8);
      }
      runtimeLive = Boolean(packet.live);
      panels.color.setLive(runtimeLive);
      if (runtimeLive && current === "color") {
        panels.color.preview();
      }
    } else if (packet.action === "suspended") {
      panels.color.endPreview();
    } else if (packet.action === "resumed") {
      divaWindow.classList.remove("window-boot");
      panels[current]?.preview();
    }
  }

  /* ==================== BOOTSTRAP ==================== */
  if (host) {
    host.addEventListener("message", event => receive(event.data));
    send("ready");
  } else {
    receive({
      action: "start",
      active: "neural",
      panels: [
        {
          panel: "neural",
          installed: true,
          editable: true,
          values: {
            Enable: 1,
            NeuralRendering: 1,
            NeuralResolutionScale: 100,
            NeuralStyle: 2,
            ShortcutMode: 2,
            KeyDLAA: 4,
            KeyMotion: 5,
            KeyReset: 6,
            KeyNR: 7,
            NeuralIntensity: 65,
            NeuralLocalTone: 85,
            NeuralLocalStructure: 75,
            NeuralSkinStructure: -25,
          },
          note: "保存后，切回游戏查看效果。",
        },
        {
          panel: "physics",
          installed: true,
          editable: true,
          values: {
            Mode: 1,
            HairEnabled: 1,
            HairHz: 30,
            HairInterpolation: 1,
            HairSmoothing: 1,
            ClothingEnabled: 1,
            ClothingHz: 30,
            ClothingInterpolation: 1,
          },
          inherited: ["HairHz", "ClothingHz"],
          note: "保存后，切回游戏查看效果。",
        },
        {
          panel: "color",
          installed: true,
          editable: true,
          values: {
            Enabled: 1,
            Mix: 100,
            Exposure: 0,
            Temperature: 6500,
            Tint: 0,
            Contrast: 0,
            Gamma: 0,
            Highlights: 0,
            Shadows: 0,
            Whites: 0,
            Blacks: 0,
            Vibrance: 0,
            Saturation: 0,
            Hue: 0,
            LiftRed: 0,
            LiftGreen: 0,
            LiftBlue: 0,
            GammaRed: 0,
            GammaGreen: 0,
            GammaBlue: 0,
            GainRed: 0,
            GainGreen: 0,
            GainBlue: 0,
          },
          note: "保存后，切回游戏查看效果。",
        },
      ],
    });
    receive({
      action: "runtime",
      code: 8,
      live: true,
      note: "神经渲染已生效",
    });
  }
})();
