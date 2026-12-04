(() => {
  const host = window.chrome?.webview;
  const send = (action, details = {}) => host?.postMessage({ action, ...details });
  const root = document.getElementById("panel-host");
  const switcher = document.getElementById("panel-switcher");
  const tabs = [...switcher.querySelectorAll("button")];
  const reduced = matchMedia("(prefers-reduced-motion: reduce)");
  const panels = {};
  let current;
  let focusBadge;
  let selectedRow;
  let runtimeLive = false;
  let opacity = 85;
  try {
    const saved = Number(localStorage.getItem("panel-opacity"));
    if (saved >= 0 && saved <= 100 && localStorage.getItem("panel-opacity") !== null) opacity = saved;
  } catch { /* Custom or read-only WebView profiles can still share opacity for this session. */ }

  function selectRow(row) {
    if (row === selectedRow) return;
    selectedRow?.removeAttribute("data-f-motion-selected");
    row.setAttribute("data-f-motion-selected", "");
    if (focusBadge) row.prepend(focusBadge);
    selectedRow = row;
  }

  function makeSlider(panel, track, spec) {
    const { label, initial, minimum = 0, maximum = 100, unit = "%", bipolar = false, opacity = false } = spec;
    const row = track.parentElement;
    const mark = track.querySelector(":scope > div.absolute[class*='left-[']");
    const fill = opacity ? track.querySelector(":scope > div[style]") : track.querySelector(":scope > div:first-child > div[style]");
    const value = [...row.querySelectorAll("span")].find(span => span.textContent.trim() === initial + unit);
    if (!mark || !fill || !value) throw new Error("Missing F slider: " + label);

    const defaultFill = fill.getAttribute("style");
    const defaultMark = mark.getAttribute("style");
    const defaultPaper = panel.style.backgroundColor;
    const input = document.createElement("input");
    input.type = "range";
    input.min = minimum;
    input.max = maximum;
    input.value = initial;
    input.setAttribute("aria-label", label);
    track.setAttribute("data-f-motion-track", opacity ? "compact" : "row");
    track.append(input);

    if (!opacity) {
      row.setAttribute("data-f-motion-focus-row", bipolar ? "bipolar" : "standard");
      fill.setAttribute("data-f-motion-fill", "");
      mark.setAttribute("data-f-motion-thumb", "");
      value.setAttribute("data-f-motion-value", "");
      const accent = [...row.querySelectorAll("span")].find(span => span.classList.contains("w-1.5"));
      accent?.setAttribute("data-f-motion-accent", "");
      input.addEventListener("focus", () => selectRow(row));
      row.addEventListener("click", event => {
        if (event.target !== input && !input.disabled) input.focus({ preventScroll: true });
      });
      if (bipolar) {
        focusBadge = [...row.children].find(child => child.textContent.includes("FOCUS [TAB]"));
        focusBadge?.setAttribute("aria-hidden", "true");
        row.classList.remove("bg-white/95", "ring-2", "ring-secondary-container/90", "ring-offset-2", "ring-offset-surface");
        accent?.classList.remove("animate-pulse");
        selectRow(row);
      }
    }

    let inheritedValue;
    function update() {
      const number = Number(input.value);
      value.textContent = (inheritedValue === number ? "继承 · " : "") + number + unit;
      if (number === initial) {
        fill.setAttribute("style", defaultFill);
        if (defaultMark === null) mark.removeAttribute("style");
        else mark.setAttribute("style", defaultMark);
        if (opacity) panel.style.backgroundColor = defaultPaper;
        return;
      }
      // Preserve the approved track's centered zero and its original -25 mark.
      const position = bipolar
        ? number >= 0 ? 50 + number / 2 : number >= -25 ? 50 + number : (100 + number) / 3
        : 100 * (number - minimum) / (maximum - minimum);
      mark.style.left = position + "%";
      if (bipolar) {
        fill.style.left = Math.min(50, position) + "%";
        fill.style.width = Math.abs(50 - position) + "%";
      } else {
        fill.style.width = position + "%";
      }
      if (opacity) panel.style.backgroundColor = `rgba(227, 253, 255, ${Math.min(1, (number + 3) / 100)})`;
    }

    input.addEventListener("input", update);
    if (bipolar) {
      const updatePointer = event => {
        const rect = track.getBoundingClientRect();
        const percent = Math.min(100, Math.max(0, 100 * (event.clientX - rect.left) / rect.width));
        const number = percent < 25 ? 3 * percent - 100 : percent <= 50 ? percent - 50 : 2 * (percent - 50);
        input.value = Math.round(number);
        update();
      };
      input.addEventListener("pointerdown", event => {
        if (input.disabled) return;
        event.preventDefault();
        input.focus({ preventScroll: true });
        input.setPointerCapture(event.pointerId);
        updatePointer(event);
      });
      input.addEventListener("pointermove", event => {
        if (input.hasPointerCapture(event.pointerId)) updatePointer(event);
      });
    }
    return {
      input, read: () => Number(input.value), write: number => { input.value = number; update(); },
      setInherited: value => { inheritedValue = value; update(); },
    };
  }

  const neuralSliders = [
    { key: "NeuralIntensity", label: "整体强度", initial: 65 },
    { key: "NeuralLocalTone", label: "局部明暗", initial: 85 },
    { key: "NeuralLocalStructure", label: "局部结构", initial: 75 },
    { key: "NeuralSkinStructure", label: "皮肤细节", initial: -25, minimum: -100, bipolar: true },
  ];
  const physicsSliders = [
    { key: "HairHz", label: "头发物理频率", initial: 30, minimum: 20, maximum: 60, unit: " Hz" },
    { key: "ClothingHz", label: "裙子／服装物理频率", initial: 30, minimum: 20, maximum: 60, unit: " Hz" },
  ];
  const physicsSwitches = ["Mode", "HairEnabled", "HairInterpolation", "HairSmoothing", "ClothingEnabled", "ClothingInterpolation"];
  const colorBasics = [
    { key: "Mix", label: "混合强度", min: 0, initial: 100 },
    { key: "Exposure", label: "曝光", min: -500, max: 500, format: value => (value / 100).toFixed(2) + " EV" },
    { key: "Temperature", label: "色温", min: 2000, max: 12000, step: 50, initial: 6500, format: value => value + " K" },
    { key: "Tint", label: "色调偏移" },
    { key: "Contrast", label: "对比度" },
    { key: "Gamma", label: "中间调亮度" },
    { key: "Highlights", label: "高光" },
    { key: "Shadows", label: "阴影" },
    { key: "Whites", label: "白色色阶" },
    { key: "Blacks", label: "黑色色阶" },
    { key: "Vibrance", label: "自然饱和度" },
    { key: "Saturation", label: "饱和度" },
    { key: "Hue", label: "色相", min: -180, max: 180, format: value => value + "°" },
  ];

  function registerColorControls(panel, controls) {
    const defaults = {};
    const pages = [...panel.querySelectorAll("[data-color-page]")];
    function addSlider(page, { key, label, min = -100, max = 100, step = 1, initial = 0, format = value => value + "%" }) {
      const row = document.createElement("label");
      row.className = "color-value rounded-lg bg-white/60";
      const caption = document.createElement("span");
      caption.className = "font-title-sm text-title-sm font-bold";
      caption.textContent = label;
      const value = document.createElement("output");
      value.className = "font-label-code text-label-code text-on-primary-fixed font-black bg-primary/90 px-space-xs rounded";
      const input = document.createElement("input");
      input.type = "range";
      input.min = min;
      input.max = max;
      input.step = step;
      input.value = initial;
      input.setAttribute("aria-label", label);
      const refresh = () => {
        const number = Number(input.value);
        const position = 100 * (number - min) / (max - min);
        const neutral = min < 0 && max > 0 ? -100 * min / (max - min) : 0;
        value.value = format(number);
        input.style.setProperty("--fill-start", Math.min(position, neutral) + "%");
        input.style.setProperty("--fill-end", Math.max(position, neutral) + "%");
      };
      input.addEventListener("input", refresh);
      row.append(caption, value, input);
      page.append(row);
      refresh();
      defaults[key] = initial;
      controls[key] = {
        input, read: () => Number(input.value), write: number => { input.value = number; refresh(); },
      };
    }
    for (const spec of colorBasics) addSlider(pages[0], spec);
    for (const [key, title] of [["Lift", "暗部"], ["Gamma", "中间调"], ["Gain", "亮部"]]) {
      const heading = document.createElement("h2");
      heading.className = "font-title-sm text-title-sm";
      heading.textContent = title;
      pages[1].append(heading);
      for (const [channel, color] of [["Red", "红"], ["Green", "绿"], ["Blue", "蓝"]])
        addSlider(pages[1], { key: key + channel, label: title + color });
    }
    const tabs = [...panel.querySelectorAll("[data-color-tab]")];
    for (const tab of tabs) tab.addEventListener("click", () => {
      for (const page of pages) page.hidden = page.dataset.colorPage !== tab.dataset.colorTab;
      for (const item of tabs) item.setAttribute("aria-pressed", String(item === tab));
    });
    return () => {
      for (const [key, value] of Object.entries(defaults)) controls[key].write(value);
    };
  }

  function makeChoice(row, attribute, initial) {
    const options = [...row.querySelectorAll("button")];
    let currentValue = initial;
    const optionValue = option => Number(option.dataset[attribute]);
    function write(value) {
      currentValue = value;
      for (const option of options) option.setAttribute("aria-pressed", String(optionValue(option) === value));
    }
    for (const option of options) option.addEventListener("click", () => write(optionValue(option)));
    return {
      read: () => currentValue, write,
      get available() { return !row.hidden; },
      setAvailable(value) { row.hidden = !value; },
      setDisabled(value) { for (const option of options) option.disabled = value; },
    };
  }

  function registerShortcuts(panel, controls) {
    const trigger = panel.querySelector("[data-nr-shortcuts]");
    const section = panel.querySelector("#nr-shortcuts");
    const modeRow = section.querySelector("#nr-shortcut-mode");
    const bindings = section.querySelector(".nr-key-bindings");
    const choices = section.querySelector(".nr-key-choices");
    const mode = makeChoice(modeRow, "keyMode", 1);
    controls.ShortcutMode = mode;
    const names = ["KeyDLAA", "KeyMotion", "KeyReset", "KeyNR"];
    let selected;
    const keys = [];
    function refresh() {
      trigger.hidden = !mode.available;
      if (!mode.available) section.hidden = true;
      bindings.hidden = mode.read() === 0;
      for (const button of bindings.children) button.setAttribute("aria-pressed", String(button.dataset.keySetting === selected));
      choices.hidden = bindings.hidden || !selected;
      for (const [key, button] of keys)
        button.disabled = names.some(name => name !== selected && controls[name].read() === key);
    }
    for (const [index, name] of names.entries()) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = "font-title-sm text-title-sm font-bold";
      button.dataset.keySetting = name;
      const label = ["DLAA", "运动矢量", "重置历史", "神经渲染"][index];
      const value = document.createElement("output");
      value.className = "font-label-code text-label-code font-black";
      let key = index + 4;
      value.textContent = "F" + key;
      button.append(label, value);
      button.addEventListener("click", () => {
        selected = selected === name ? undefined : name;
        refresh();
      });
      bindings.append(button);
      controls[name] = {
        get available() { return mode.available; },
        read: () => key,
        write: next => { key = next; value.textContent = "F" + next; },
        setDisabled: disabled => { button.disabled = disabled; },
      };
    }
    for (let key = 1; key <= 12; ++key) {
      if (key === 8) continue;
      const button = document.createElement("button");
      button.type = "button";
      button.className = "font-label-code text-label-code font-bold";
      button.textContent = "F" + key;
      button.addEventListener("click", () => {
        if (selected) controls[selected].write(key);
        selected = undefined;
        refresh();
      });
      keys.push([key, button]);
      choices.append(button);
    }
    modeRow.addEventListener("click", refresh);
    trigger.addEventListener("click", () => {
      section.hidden = !section.hidden;
      trigger.setAttribute("aria-expanded", String(!section.hidden));
    });
    return refresh;
  }

  function register(name, specs, switchKeys) {
    const root = document.querySelector(`[data-f-panel="${name}"]`);
    root.id = name;
    root.setAttribute("role", "tabpanel");
    root.setAttribute("aria-labelledby", "switch-" + name);
    const controls = {};
    let refreshShortcuts;
    const resetColor = name === "color" ? registerColorControls(root, controls) : null;
    const tracks = [...root.querySelectorAll("div.relative.flex.items-center")].filter(track =>
      track.querySelector(":scope > div.absolute[class*='left-[']") && !track.classList.contains("cursor-pointer"));
    specs.forEach((spec, index) => { controls[spec.key] = makeSlider(root, tracks[index], spec); });
    if (name === "neural") {
      controls.NeuralResolutionScale = makeChoice(root.querySelector("#nr-resolution"), "nrScale", 100);
      controls.NeuralStyle = makeChoice(root.querySelector("#nr-style"), "nrStyle", 2);
      refreshShortcuts = registerShortcuts(root, controls);
    }
    const opacitySlider = makeSlider(root, tracks[specs.length], { label: "窗口不透明度", initial: 85, opacity: true });
    opacitySlider.write(opacity);
    opacitySlider.input.addEventListener("input", () => {
      opacity = opacitySlider.read();
      for (const panel of Object.values(panels)) {
        if (panel.opacitySlider !== opacitySlider) panel.opacitySlider.write(opacity);
      }
    });
    opacitySlider.input.addEventListener("change", () => {
      try { localStorage.setItem("panel-opacity", String(opacity)); } catch { /* Use the session value. */ }
    });

    const switches = [...root.querySelectorAll("input[type='checkbox']")];
    const pin = switches.pop();
    const switchLabels = {
      Mode: "启用物理修正", NeuralRendering: "启用内置神经渲染", Enable: "DLAA 抗锯齿",
      Enabled: "启用调色",
      HairEnabled: "头发物理修正", HairInterpolation: "头发显示插值", HairSmoothing: "额外平滑",
      ClothingEnabled: "裙子／服装物理修正", ClothingInterpolation: "裙子／服装显示插值",
    };
    switchKeys.forEach((key, index) => {
      const input = switches[index];
      input.setAttribute("aria-label", switchLabels[key]);
      const state = [...input.closest("label").querySelectorAll("span")].find(span => span.textContent.trim() === "ON");
      const update = () => { state.textContent = input.checked ? "ON" : "OFF"; };
      input.addEventListener("change", update);
      controls[key] = { input, read: () => input.checked ? 1 : 0, write: value => { input.checked = value === 1; update(); } };
      if (key === "Enable") {
        const row = root.querySelector("[data-dlaa-toggle]");
        Object.defineProperty(controls[key], "available", { get: () => !row.hidden });
        controls[key].setAvailable = available => { row.hidden = !available; };
      }
    });
    const sync = (enabled) => {
      if (name === "physics") controls.HairSmoothing.input.disabled = !enabled || !controls.HairInterpolation.input.checked;
    };

    const buttons = [...root.querySelectorAll("button")];
    const save = buttons.find(button => button.textContent.trim() === "应用并保存");
    const reload = buttons.find(button => button.textContent.trim() === "重新读取");
    const status = [...root.querySelectorAll("span")].find(span => span.textContent.trim() === "保存后，切回游戏查看效果。");
    status.setAttribute("role", "status");
    const resetButton = root.querySelector("[data-color-reset]");
    const compare = root.querySelector("[data-color-compare]");
    let savedValues = {};
    let sentValues;
    let comparing = false;
    let previewTimer;
    const readValues = () => Object.fromEntries(Object.entries(controls)
      .filter(([, field]) => field.available !== false)
      .map(([key, field]) => [key, field.read()]));
    function sendPreview() {
      clearTimeout(previewTimer);
      previewTimer = undefined;
      if (compare && current === "color" && runtimeLive && state.editable)
        send("preview", { mode: comparing ? 2 : 1, values: comparing ? undefined : readValues() });
    }
    function preview() {
      if (compare && previewTimer === undefined) previewTimer = setTimeout(sendPreview, 16);
    }
    function compareState(state) {
      comparing = state;
      compare?.setAttribute("aria-pressed", String(state));
    }
    if (compare) {
      const hold = () => { compareState(true); sendPreview(); };
      const release = () => { compareState(false); sendPreview(); };
      compare.addEventListener("pointerdown", event => {
        if (event.button !== 0) return;
        if (event.isTrusted) compare.setPointerCapture(event.pointerId);
        hold();
      });
      for (const event of ["pointerup", "pointercancel", "lostpointercapture", "blur"])
        compare.addEventListener(event, release);
      compare.addEventListener("keydown", event => {
        if (event.key === " " || event.key === "Enter") { event.preventDefault(); hold(); }
      });
      compare.addEventListener("keyup", event => {
        if (event.key === " " || event.key === "Enter") release();
      });
      root.addEventListener("input", event => {
        if (event.target.matches(".color-value input")) preview();
      });
      controls.Enabled.input.addEventListener("change", preview);
      resetButton.addEventListener("click", () => {
        resetColor();
        status.textContent = "已恢复默认值。";
        preview();
      });
    }

    const state = { root, controls, status, pin, opacitySlider, editable: false, preview,
      endPreview: () => {
        clearTimeout(previewTimer);
        previewTimer = undefined;
        compareState(false);
        if (compare) send("preview", { mode: 0 });
      },
      setLive: live => { if (compare) compare.hidden = !live; } };
    panels[name] = state;
    const actions = {
      load: { button: reload, caption: reload, label: reload.textContent.trim() },
      save: { button: save, caption: save.querySelector("span") || save, label: save.textContent.trim() },
    };
    for (const [operation, entry] of Object.entries(actions)) entry.button.dataset.panelAction = operation;
    let pending;
    let resetFeedback;
    function refreshActions() {
      reload.disabled = Boolean(pending);
      save.disabled = Boolean(pending) || !state.editable;
    }
    function resetActions() {
      clearTimeout(resetFeedback);
      for (const entry of Object.values(actions)) {
        delete entry.button.dataset.panelActionState;
        entry.caption.textContent = entry.label;
      }
    }
    function request(operation, values) {
      if (!host || pending || (operation === "save" && !state.editable)) return;
      resetActions();
      pending = operation;
      sentValues = values;
      const entry = actions[operation];
      entry.button.dataset.panelActionState = "pending";
      entry.caption.textContent = operation === "save" ? "正在保存" : "正在读取";
      refreshActions();
      send(operation, { panel: name, values });
    }
    if (name === "physics") controls.HairInterpolation.input.addEventListener("change", () => sync(state.editable));
    pin.addEventListener("change", () => send("pin", { enabled: pin.checked }));
    reload.addEventListener("click", () => request("load"));
    save.addEventListener("click", () => request("save", readValues()));
    const header = root.querySelector("div.cursor-move");
    header.addEventListener("pointerdown", event => {
      if (event.button === 0 && !event.target.closest("button")) send("drag");
    });
    for (const button of buttons.filter(button => button.title === "关闭" || button.title === "最小化")) {
      button.setAttribute("aria-label", button.title);
      button.addEventListener("click", () => send("hide"));
    }

    state.apply = (packet, preserveEdits = false) => {
      state.editable = packet.editable;
      if (resetButton) resetButton.disabled = !packet.editable;
      if (compare) compare.disabled = !packet.editable;
      for (const [key, field] of Object.entries(controls)) {
        if (field.setAvailable && packet.values) field.setAvailable(Object.hasOwn(packet.values, key));
        if (field.setDisabled) field.setDisabled(!packet.editable);
        else field.input.disabled = !packet.editable;
        if (packet.values && Object.hasOwn(packet.values, key)) {
          if (!preserveEdits || !Object.hasOwn(savedValues, key) || field.read() === savedValues[key]) field.write(packet.values[key]);
          field.setInherited?.(packet.inherited?.includes(key) ? packet.values[key] : undefined);
        }
      }
      if (packet.values) savedValues = packet.values;
      if (packet.operation === "save" && packet.ok && sentValues) {
        for (const key of ["HairHz", "ClothingHz"])
          if (sentValues[key] !== savedValues[key]) controls[key]?.setInherited(undefined);
        savedValues = sentValues;
      }
      if (packet.operation === pending) pending = null;
      refreshActions();
      refreshShortcuts?.();
      sync(packet.editable);
      status.textContent = packet.note;
      if (packet.operation && actions[packet.operation]) {
        const entry = actions[packet.operation];
        entry.button.dataset.panelActionState = packet.ok ? "success" : "error";
        entry.caption.textContent = packet.ok
          ? (packet.operation === "save" ? "✓ 已保存" : "✓ 已读取")
          : (packet.operation === "save" ? "保存失败" : "读取失败");
        if (!reduced.matches) entry.button.animate([{ translate: "0 2px" }, { translate: "0 0" }], { duration: 130 });
        resetFeedback = setTimeout(resetActions, 2000);
      }
      if (current === name && (packet.values || (packet.operation === "save" && packet.ok))) preview();
    };
    return state;
  }

  const play = () => {
    if (current && !reduced.matches) panels[current].root.animate(
      [{ transform: "translateY(6px)", opacity: 0 }, { transform: "translateY(0)", opacity: 1 }],
      { duration: 160, easing: "cubic-bezier(0.2, 0.72, 0.3, 1)" }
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

  function show(name) {
    if (!panels[name] || !panels[name].installed) return;
    if (current && current !== name) panels[current].endPreview();
    current = name;
    for (const [key, panel] of Object.entries(panels)) panel.root.hidden = key !== name;
    for (const tab of tabs) tab.setAttribute("aria-selected", String(tab.dataset.panelTab === name));
    send("pin", { enabled: panels[name].pin.checked });
    reportHeight();
    play();
    panels[name].preview();
  }

  register("neural", neuralSliders, ["Enable", "NeuralRendering"]);
  register("physics", physicsSliders, physicsSwitches);
  register("color", [], ["Enabled"]);
  new ResizeObserver(reportHeight).observe(root);
  for (const tab of tabs) tab.addEventListener("click", () => show(tab.dataset.panelTab));
  addEventListener("keydown", event => {
    if (event.key === "Escape") { event.preventDefault(); send("hide"); }
  });

  function receive(packet) {
    if (packet.action === "start") {
      for (const record of packet.panels) {
        panels[record.panel].installed = record.installed;
        panels[record.panel].apply(record);
      }
      for (const tab of tabs) tab.hidden = !panels[tab.dataset.panelTab].installed;
      switcher.hidden = tabs.filter(tab => !tab.hidden).length < 2;
      show(packet.active);
    } else if (packet.action === "state" && panels[packet.panel]) {
      panels[packet.panel].apply(packet);
    } else if (packet.action === "shown") {
      for (const record of packet.panels || []) panels[record.panel].apply(record, true);
      play();
      panels[current]?.preview();
    } else if (packet.action === "runtime") {
      const status = document.querySelector("[data-nr-runtime]");
      status.textContent = packet.note;
      status.dataset.active = String(packet.code === 8);
      runtimeLive = packet.live;
      panels.color.setLive(runtimeLive);
      if (runtimeLive && current === "color") panels.color.preview();
    } else if (packet.action === "suspended") {
      panels.color.endPreview();
    } else if (packet.action === "resumed") {
      panels[current]?.preview();
    }
  }

  if (host) {
    host.addEventListener("message", event => receive(event.data));
    send("ready");
  } else {
    receive({ action: "start", active: "neural", panels: [
      { panel: "neural", installed: true, editable: true, values: { NeuralResolutionScale: 100, NeuralStyle: 2 }, note: "保存后，切回游戏查看效果。" },
      { panel: "physics", installed: true, editable: true, note: "保存后，切回游戏查看效果。" },
      { panel: "color", installed: true, editable: true, note: "保存后，切回游戏查看效果。" },
    ] });
  }
})();
