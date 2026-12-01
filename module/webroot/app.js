// SPDX-License-Identifier: GPL-2.0-only
"use strict";

const SCRIPT = "/data/adb/modules/fgetpriority/webui.sh";
let serial = 0;
let busy = false;
let dirty = false;
let latest = null;

const $ = (id) => document.getElementById(id);
const rulesText = $("rulesText");

function encodeBase64(text) {
  const bytes = new TextEncoder().encode(text);
  let binary = "";
  for (const byte of bytes) binary += String.fromCharCode(byte);
  return btoa(binary);
}

function decodeBase64(text) {
  if (!text) return "";
  try {
    const binary = atob(text.replace(/\s+/g, ""));
    const bytes = Uint8Array.from(binary, (c) => c.charCodeAt(0));
    return new TextDecoder().decode(bytes);
  } catch (_) {
    try { return decodeURIComponent(escape(atob(text))); } catch (_) { return ""; }
  }
}

/*
 * KernelSU WebUI variants differ: some call the third-argument callback, some
 * return a Promise/string, and some return {errno, stdout, stderr}. Accept all
 * of them and settle once.
 */
function exec(command, timeout = 30000) {
  return new Promise((resolve, reject) => {
    if (!window.ksu || typeof window.ksu.exec !== "function") {
      reject(new Error("请从 KernelSU 管理器打开此页面"));
      return;
    }

    let settled = false;
    const name = "fgpCallback" + (++serial);
    const timer = setTimeout(() => {
      if (settled) return;
      settled = true;
      delete window[name];
      reject(new Error("命令超时"));
    }, timeout);

    const finish = (code, stdout, stderr) => {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      delete window[name];
      if (Number(code) !== 0) {
        reject(new Error(String(stderr || stdout || "命令失败").trim()));
        return;
      }
      resolve(String(stdout || ""));
    };

    window[name] = finish;
    let result;
    try {
      result = window.ksu.exec(command, "{}", name);
    } catch (_) {
      try {
        result = window.ksu.exec(command);
      } catch (error) {
        finish(1, "", error && error.message ? error.message : String(error));
        return;
      }
    }

    const handle = (value) => {
      if (typeof value === "string") {
        finish(0, value, "");
      } else if (value && typeof value === "object") {
        finish(value.errno ?? value.code ?? 0, value.stdout ?? "", value.stderr ?? "");
      } else if (value !== undefined) {
        finish(0, String(value), "");
      }
    };

    if (result && typeof result.then === "function") {
      result.then(handle, (error) => finish(1, "", error && error.message ? error.message : String(error)));
    } else if (typeof result === "string" || (result && typeof result === "object")) {
      handle(result);
    }
  });
}

function parseStatus(text) {
  const trimmed = String(text || "").trim();
  try {
    return JSON.parse(trimmed);
  } catch (_) {
    throw new Error("后端返回无效 JSON: " + trimmed.slice(0, 160));
  }
}

function show(message, kind) {
  const node = $("message");
  node.textContent = message || "";
  node.className = "message" + (kind ? " " + kind : "");
}

function setBusy(value) {
  busy = value;
  for (const id of ["apply", "syncHma", "loadContract", "clear", "reload", "refresh"]) {
    const button = $(id);
    if (!button) continue;
    button.disabled = value;
  }
  if (latest) render(latest, true);
}

function render(data, keepText) {
  latest = data;
  const loaded = !!data.loaded;
  const badge = $("loaded");
  badge.textContent = loaded ? "已加载" : "未加载";
  badge.className = "badge " + (loaded ? "good" : "bad");

  $("rules").textContent = data.rules ?? "-";
  $("wildcards").textContent = data.wildcards ?? "-";
  $("hook").textContent = data.hook || "-";
  $("source").textContent = data.source === "contract" ? "契约" : data.source === "hma" ? "HMA-OSS" : "手动";
  $("contract").textContent = data.contract ? "契约可用" : "契约不存在";
  $("contract").title = data.contractPath || "";
  $("hma").textContent = data.hmaConfig ? "HMA 配置可用" : "HMA 配置未找到";
  $("hma").title = data.hmaConfigPath || "";
  $("vermagic").textContent = data.vermagic || "-";
  $("generation").textContent = data.generation ?? "-";
  $("lastError").textContent = data.last_error ?? "-";

  if (!keepText && !dirty) {
    rulesText.value = decodeBase64(data.textB64 || "");
  }

  const contractButton = $("loadContract");
  contractButton.disabled = busy || !loaded || !data.contract;
  $("syncHma").disabled = busy || !loaded || !data.hmaConfig;
  $("apply").disabled = busy || !loaded;
  $("clear").disabled = busy;
  $("reload").disabled = busy;

  if (!loaded) {
    show("模块尚未加载；可点“重新加载 LKM”，或查看 /data/adb/fgetpriority/load.log", "err");
  } else if ((data.last_error ?? 0) !== 0) {
    show("最近一次规则下发失败，last_error=" + data.last_error, "err");
  }
}

async function refresh(silent) {
  try {
    const data = parseStatus(await exec("sh " + SCRIPT + " status"));
    render(data, false);
    if (!silent) show("已刷新", "ok");
  } catch (error) {
    if (!silent) show(error.message, "err");
  }
}

async function run(action, args, success) {
  if (busy) return;
  setBusy(true);
  try {
    const data = parseStatus(await exec("sh " + SCRIPT + " " + action + (args ? " " + args : ""), 45000));
    dirty = false;
    render(data, false);
    show(success, "ok");
  } catch (error) {
    show(error.message, "err");
  } finally {
    setBusy(false);
  }
}

function bind() {
  rulesText.addEventListener("input", () => { dirty = true; });

  $("apply").addEventListener("click", () => {
    const text = rulesText.value;
    if (!text.trim() && !confirm("应用空规则会清空隐藏，继续？")) return;
    run("set", encodeBase64(text), "手动规则已应用");
  });

  $("loadContract").addEventListener("click", () => {
    run("contract", "", "已从契约文件加载");
  });

  $("syncHma").addEventListener("click", () => {
    run("hma", "", "已从 HMA-OSS 同步");
  });

  $("clear").addEventListener("click", () => {
    if (!confirm("清空内核规则并切换到手动来源？")) return;
    run("clear", "", "规则已清空");
  });

  $("reload").addEventListener("click", () => {
    run("reload", "", "LKM 已重新加载并应用规则");
  });

  $("refresh").addEventListener("click", () => refresh(false));

  setInterval(() => {
    if (!busy) refresh(true);
  }, 10000);
}

bind();
refresh(true);