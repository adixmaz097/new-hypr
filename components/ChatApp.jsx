"use client";

import {
  ArrowUp,
  Check,
  ChevronDown,
  CircleAlert,
  Command,
  Cpu,
  LoaderCircle,
  MessageSquare,
  Moon,
  PanelLeftClose,
  PanelLeftOpen,
  Plus,
  RefreshCw,
  Search,
  Server,
  Settings2,
  Sparkles,
  Square,
  Sun,
  Trash2,
  Wifi,
  WifiOff,
  X,
} from "lucide-react";
import { useCallback, useEffect, useMemo, useRef, useState } from "react";

const STORAGE_KEYS = {
  theme: "rabit.theme",
  chats: "rabit.chats",
  activeChat: "rabit.activeChat",
  serverUrl: "rabit.serverUrl",
  model: "rabit.model",
};

function makeId() {
  return `${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 9)}`;
}

function titleFromMessage(text) {
  const compact = text.replace(/\s+/g, " ").trim();
  return compact.length > 44 ? `${compact.slice(0, 44).trimEnd()}…` : compact || "New conversation";
}

function getHistoryGroup(value) {
  const date = new Date(value);
  if (Number.isNaN(date.getTime())) return "OLDER";
  const now = new Date();
  const startOfToday = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime();
  const startOfDate = new Date(date.getFullYear(), date.getMonth(), date.getDate()).getTime();
  const daysAgo = Math.floor((startOfToday - startOfDate) / 86_400_000);
  if (daysAgo <= 0) return "TODAY";
  if (daysAgo === 1) return "YESTERDAY";
  if (daysAgo < 7) return "PREVIOUS 7 DAYS";
  return date.toLocaleDateString(undefined, { month: "long", year: date.getFullYear() !== now.getFullYear() ? "numeric" : undefined }).toUpperCase();
}

function displayModelName(model) {
  if (!model) return "Choose a model";
  const rawName = model.name || model.id || "Local model";
  const name = rawName.split(/[\\/]/).filter(Boolean).pop() || rawName;
  return name.length > 32 ? `${name.slice(0, 17)}…${name.slice(-11)}` : name;
}

function LogoMark({ large = false }) {
  return (
    <span className={`logo-mark${large ? " logo-mark-large" : ""}`} aria-hidden="true">
      <svg viewBox="0 0 40 40" fill="none">
        <path d="M10.1 13.3V7.9c0-1.6 2.4-2.1 2.9-.5l2.2 6.3" />
        <path d="m22.4 13.3 2.1-6c.6-1.6 3-.9 2.7.8l-.8 6.4" />
        <path d="M9.5 20.2c0-4.1 3-7 7.3-7h7.1c4.7 0 7.4 2.9 7.4 7.1v.4c0 3.7-2.4 6.5-6.2 7l4.4 5h-6.2l-4.2-4.8h-3.7v4.8H9.5V20.2Z" />
        <circle cx="17.2" cy="20.1" r="1.1" className="logo-eye" />
        <circle cx="24.3" cy="20.1" r="1.1" className="logo-eye" />
      </svg>
    </span>
  );
}

function ThemePreview({ theme }) {
  return (
    <div className={`theme-preview ${theme === "light" ? "preview-light" : "preview-carbon"}`} aria-hidden="true">
      <div className="preview-sidebar"><i /><i /><i /></div>
      <div className="preview-main">
        <span />
        <span />
        <span />
        <b />
      </div>
    </div>
  );
}

function ThinkingIndicator() {
  return (
    <div className="thinking-indicator" role="status" aria-label="Rabit is thinking">
      <div className="thinking-icon-wrap"><Sparkles size={15} strokeWidth={1.8} /></div>
      <div className="thinking-copy">
        <span className="thinking-label">Thinking through that</span>
        <div className="thinking-shimmer" aria-hidden="true"><i /><i /><i /></div>
      </div>
      <span className="thinking-pulse" aria-hidden="true" />
    </div>
  );
}

function MessageBubble({ message, modelName }) {
  const isUser = message.role === "user";
  return (
    <article className={`message-row ${isUser ? "message-user" : "message-assistant"}`}>
      {!isUser && <LogoMark />}
      <div className="message-stack">
        <div className="message-meta">
          <span className="message-author">{isUser ? "You" : "Rabit"}</span>
          {!isUser && modelName && <span className="message-model">{modelName}</span>}
          {message.error && <span className="message-error-label"><CircleAlert size={12} /> connection issue</span>}
        </div>
        {isUser ? (
          <div className="user-bubble">{message.content}</div>
        ) : message.isStreaming && !message.content ? (
          <ThinkingIndicator />
        ) : (
          <div className={`assistant-copy${message.error ? " assistant-copy-error" : ""}`}>
            <span>{message.content}</span>
            {message.isStreaming && <span className="stream-caret" aria-hidden="true" />}
          </div>
        )}
      </div>
    </article>
  );
}

export default function ChatApp() {
  const [theme, setTheme] = useState("carbon");
  const [chats, setChats] = useState([]);
  const [activeChatId, setActiveChatId] = useState(null);
  const [serverUrl, setServerUrl] = useState("");
  const [serverUrlInput, setServerUrlInput] = useState("");
  const [selectedModel, setSelectedModel] = useState("");
  const [connection, setConnection] = useState(null);
  const [isChecking, setIsChecking] = useState(true);
  const [isHydrated, setIsHydrated] = useState(false);
  const [sidebarOpen, setSidebarOpen] = useState(true);
  const [mobileSidebarOpen, setMobileSidebarOpen] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [modelMenuOpen, setModelMenuOpen] = useState(false);
  const [searchQuery, setSearchQuery] = useState("");
  const [draft, setDraft] = useState("");
  const [sending, setSending] = useState(false);
  const [notice, setNotice] = useState("");

  const textareaRef = useRef(null);
  const messagesEndRef = useRef(null);
  const abortControllerRef = useRef(null);
  const checkedOnceRef = useRef(false);
  const modelMenuRef = useRef(null);
  const modelButtonRef = useRef(null);

  useEffect(() => {
    try {
      const savedTheme = localStorage.getItem(STORAGE_KEYS.theme);
      if (savedTheme === "light" || savedTheme === "carbon") setTheme(savedTheme);

      const savedChats = JSON.parse(localStorage.getItem(STORAGE_KEYS.chats) || "[]");
      if (Array.isArray(savedChats)) {
        setChats(savedChats
          .filter((chat) => chat && chat.id && Array.isArray(chat.messages))
          .map((chat) => ({
            ...chat,
            messages: chat.messages.map((message) => message?.isStreaming
              ? { ...message, content: message.content || "Generation stopped when Rabit was closed.", isStreaming: false }
              : message),
          })));
      }

      const savedServerUrl = localStorage.getItem(STORAGE_KEYS.serverUrl) || "";
      setServerUrl(savedServerUrl);
      setServerUrlInput(savedServerUrl);

      setSelectedModel(localStorage.getItem(STORAGE_KEYS.model) || "");
      setActiveChatId(localStorage.getItem(STORAGE_KEYS.activeChat) || null);
    } catch {
      // A damaged local preference should never prevent the chat from opening.
    }
    setIsHydrated(true);
  }, []);

  useEffect(() => {
    if (!isHydrated) return;
    localStorage.setItem(STORAGE_KEYS.theme, theme);
    localStorage.setItem(STORAGE_KEYS.chats, JSON.stringify(chats));
    localStorage.setItem(STORAGE_KEYS.serverUrl, serverUrl);
    localStorage.setItem(STORAGE_KEYS.model, selectedModel);
    if (activeChatId) localStorage.setItem(STORAGE_KEYS.activeChat, activeChatId);
    else localStorage.removeItem(STORAGE_KEYS.activeChat);
  }, [theme, chats, serverUrl, selectedModel, activeChatId, isHydrated]);

  const checkConnection = useCallback(async (showProgress = false) => {
    if (showProgress || !checkedOnceRef.current) setIsChecking(true);
    const query = serverUrl ? `?url=${encodeURIComponent(serverUrl)}` : "";
    try {
      const response = await fetch(`/api/llama/status${query}`, { cache: "no-store" });
      const result = await response.json();
      setConnection(result);
    } catch {
      setConnection({
        connected: false,
        models: [],
        message: "Rabit could not reach its local connection service.",
      });
    } finally {
      checkedOnceRef.current = true;
      setIsChecking(false);
    }
  }, [serverUrl]);

  useEffect(() => {
    if (!isHydrated) return undefined;
    checkConnection(true);
    const interval = window.setInterval(() => checkConnection(false), 8_000);
    return () => window.clearInterval(interval);
  }, [isHydrated, checkConnection]);

  useEffect(() => {
    if (!connection?.connected || !connection.models?.length) return;
    if (!connection.models.some((model) => model.id === selectedModel)) {
      setSelectedModel(connection.models[0].id);
    }
  }, [connection, selectedModel]);

  const activeChat = useMemo(
    () => chats.find((chat) => chat.id === activeChatId) || null,
    [chats, activeChatId],
  );
  const messages = activeChat?.messages || [];
  const connected = Boolean(connection?.connected);
  const availableModels = connection?.models || [];
  const selectedModelInfo = availableModels.find((model) => model.id === selectedModel) || null;
  const currentModelLabel = connected
    ? displayModelName(selectedModelInfo || availableModels[0])
    : "No model detected";

  const visibleChats = useMemo(() => {
    const needle = searchQuery.trim().toLowerCase();
    return [...chats]
      .sort((a, b) => new Date(b.updatedAt || 0).getTime() - new Date(a.updatedAt || 0).getTime())
      .filter((chat) => !needle || (chat.title || "").toLowerCase().includes(needle));
  }, [chats, searchQuery]);

  const historyGroups = useMemo(() => {
    const groups = new Map();
    for (const chat of visibleChats) {
      const group = getHistoryGroup(chat.updatedAt);
      if (!groups.has(group)) groups.set(group, []);
      groups.get(group).push(chat);
    }
    const preferred = ["TODAY", "YESTERDAY", "PREVIOUS 7 DAYS"];
    return [...groups.entries()].sort(([a], [b]) => {
      const aIndex = preferred.indexOf(a);
      const bIndex = preferred.indexOf(b);
      if (aIndex !== -1 || bIndex !== -1) return (aIndex === -1 ? 99 : aIndex) - (bIndex === -1 ? 99 : bIndex);
      return a.localeCompare(b);
    });
  }, [visibleChats]);

  useEffect(() => {
    const end = messagesEndRef.current;
    if (!end) return;
    end.scrollIntoView({ behavior: sending ? "auto" : "smooth", block: "end" });
  }, [messages, sending, activeChatId]);

  useEffect(() => {
    if (!modelMenuOpen) return undefined;
    const closeOnOutsideClick = (event) => {
      if (modelMenuRef.current?.contains(event.target) || modelButtonRef.current?.contains(event.target)) return;
      setModelMenuOpen(false);
    };
    window.addEventListener("pointerdown", closeOnOutsideClick);
    return () => window.removeEventListener("pointerdown", closeOnOutsideClick);
  }, [modelMenuOpen]);

  useEffect(() => {
    const onKeyDown = (event) => {
      if (event.key === "Escape") {
        setSettingsOpen(false);
        setModelMenuOpen(false);
        setMobileSidebarOpen(false);
      }
      if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "k") {
        event.preventDefault();
        startNewChat();
      }
      if ((event.metaKey || event.ctrlKey) && event.key === ",") {
        event.preventDefault();
        setSettingsOpen(true);
      }
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
    // startNewChat is intentionally the latest action for the global shortcut.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  function startNewChat() {
    if (sending) abortControllerRef.current?.abort();
    setActiveChatId(null);
    setDraft("");
    setNotice("");
    setMobileSidebarOpen(false);
    setModelMenuOpen(false);
    window.setTimeout(() => textareaRef.current?.focus(), 80);
  }

  function openSettings() {
    setServerUrlInput(serverUrl);
    setSettingsOpen(true);
    setMobileSidebarOpen(false);
  }

  function saveServerSettings(event) {
    event.preventDefault();
    setServerUrl(serverUrlInput.trim());
    setSettingsOpen(false);
    setNotice("");
  }

  function selectChat(chatId) {
    setActiveChatId(chatId);
    setMobileSidebarOpen(false);
    setNotice("");
  }

  function removeChat(event, chatId) {
    event.stopPropagation();
    setChats((current) => current.filter((chat) => chat.id !== chatId));
    if (activeChatId === chatId) setActiveChatId(null);
  }

  function updateAssistantMessage(chatId, messageId, nextContent, extra = {}) {
    setChats((current) => current.map((chat) => {
      if (chat.id !== chatId) return chat;
      return {
        ...chat,
        messages: chat.messages.map((message) =>
          message.id === messageId ? { ...message, content: nextContent, ...extra } : message,
        ),
      };
    }));
  }

  function appendAssistantText(chatId, messageId, fullText) {
    setChats((current) => current.map((chat) => {
      if (chat.id !== chatId) return chat;
      return {
        ...chat,
        messages: chat.messages.map((message) =>
          message.id === messageId ? { ...message, content: fullText } : message,
        ),
      };
    }));
  }

  async function handleSubmit(event) {
    event.preventDefault();
    if (sending) {
      abortControllerRef.current?.abort();
      return;
    }

    const text = draft.trim();
    if (!text) return;
    if (!connected || !selectedModel) {
      setNotice("Start llama.cpp or choose a local server in Settings before sending a message.");
      return;
    }

    const existingChat = activeChat;
    const chatId = existingChat?.id || makeId();
    const assistantId = makeId();
    const userMessage = { id: makeId(), role: "user", content: text, createdAt: new Date().toISOString() };
    const assistantMessage = { id: assistantId, role: "assistant", content: "", model: selectedModel, isStreaming: true, createdAt: new Date().toISOString() };
    const nextMessages = [...(existingChat?.messages || []), userMessage, assistantMessage];
    const now = new Date().toISOString();
    const nextChat = {
      id: chatId,
      title: existingChat?.title || titleFromMessage(text),
      updatedAt: now,
      messages: nextMessages,
    };

    setChats((current) => {
      const exists = current.some((chat) => chat.id === chatId);
      return exists
        ? current.map((chat) => chat.id === chatId ? nextChat : chat)
        : [nextChat, ...current];
    });
    setActiveChatId(chatId);
    setDraft("");
    setNotice("");
    if (textareaRef.current) textareaRef.current.style.height = "auto";
    setSending(true);

    const controller = new AbortController();
    abortControllerRef.current = controller;
    let answer = "";

    const append = (textChunk) => {
      if (!textChunk) return;
      answer += textChunk;
      appendAssistantText(chatId, assistantId, answer);
    };

    try {
      const response = await fetch("/api/llama/chat", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          baseUrl: connection.baseUrl,
          model: selectedModel,
          messages: [
            ...(existingChat?.messages || [])
              .filter((message) => message.content && !message.error && ["user", "assistant", "system"].includes(message.role))
              .map(({ role, content }) => ({ role, content })),
            { role: "user", content: text },
          ],
        }),
        signal: controller.signal,
      });

      if (!response.ok) {
        let errorMessage = "Could not reach llama.cpp. Check that your local server is running.";
        try {
          const body = await response.json();
          if (body?.error) errorMessage = body.error;
        } catch {
          // Keep the friendly fallback if the proxy did not return JSON.
        }
        throw new Error(errorMessage);
      }

      const contentType = response.headers.get("content-type") || "";
      if (contentType.includes("application/json")) {
        const result = await response.json();
        const content = result?.choices?.[0]?.message?.content;
        if (typeof content === "string") append(content);
        else if (Array.isArray(content)) append(content.map((part) => part?.text || "").join(""));
      } else if (response.body) {
        const reader = response.body.getReader();
        const decoder = new TextDecoder();
        let buffer = "";
        let finished = false;

        const processFrame = (frame) => {
          const data = frame
            .split(/\r?\n/)
            .filter((line) => line.startsWith("data:"))
            .map((line) => line.slice(5).trimStart())
            .join("\n");
          if (!data) return;
          if (data.trim() === "[DONE]") {
            finished = true;
            return;
          }
          try {
            const payload = JSON.parse(data);
            const delta = payload?.choices?.[0]?.delta?.content;
            if (typeof delta === "string") append(delta);
            else if (Array.isArray(delta)) append(delta.map((part) => part?.text || "").join(""));
          } catch {
            // Ignore keep-alive frames or malformed partial events.
          }
        };

          while (true) {
            const { value, done } = await reader.read();
            buffer += decoder.decode(value || new Uint8Array(), { stream: !done });
            let separator;
            while ((separator = buffer.match(/\r?\n\r?\n/))) {
              const index = separator.index;
              processFrame(buffer.slice(0, index));
              buffer = buffer.slice(index + separator[0].length);
              if (finished) break;
            }
            if (finished) {
              reader.cancel().catch(() => {});
              break;
            }
            if (done) break;
          }
          if (!finished && buffer.trim()) processFrame(buffer);
      }

      if (!answer) {
        updateAssistantMessage(chatId, assistantId, "The model returned an empty response. Try again or check the llama.cpp server logs.", { isStreaming: false, error: true });
      } else {
        updateAssistantMessage(chatId, assistantId, answer, { isStreaming: false });
      }
    } catch (error) {
      if (error?.name === "AbortError") {
        updateAssistantMessage(chatId, assistantId, answer, { isStreaming: false });
      } else {
        const friendlyMessage = error?.message || "Something went wrong while contacting your local model.";
        updateAssistantMessage(chatId, assistantId, friendlyMessage, { isStreaming: false, error: true });
        setNotice(friendlyMessage);
      }
    } finally {
      setSending(false);
      abortControllerRef.current = null;
      checkConnection(false);
    }
  }

  function handleTextareaKeyDown(event) {
    if (event.key === "Enter" && !event.shiftKey && !event.nativeEvent.isComposing) {
      event.preventDefault();
      event.currentTarget.form?.requestSubmit();
    }
  }

  function fillPrompt(prompt) {
    setDraft(prompt);
    setNotice("");
    window.setTimeout(() => textareaRef.current?.focus(), 40);
  }

  const promptSuggestions = [
    { label: "Think through an idea", prompt: "Help me think through an idea. Ask me a few questions to get started." },
    { label: "Explain something simply", prompt: "Explain a complex idea in simple, everyday language." },
    { label: "Write with clarity", prompt: "Help me write a clear, thoughtful message about…" },
  ];

  const runtimeText = connected
    ? "Local server connected"
    : isChecking
      ? "Looking for llama.cpp…"
      : "llama.cpp not detected";

  return (
    <div className={`rabit-app ${theme === "light" ? "theme-light" : "theme-carbon"} ${sidebarOpen ? "" : "sidebar-collapsed"} ${mobileSidebarOpen ? "mobile-sidebar-open" : ""}`} data-theme={theme}>
      <aside className="sidebar" aria-label="Chat sidebar">
        <div className="sidebar-inner">
          <div className="brand-row">
            <div className="brand-lockup">
              <LogoMark />
              <span className="brand-name">Rabit</span>
              <span className="brand-local">LOCAL AI</span>
            </div>
            <button className="icon-button sidebar-collapse" type="button" aria-label="Collapse sidebar" title="Collapse sidebar" onClick={() => setSidebarOpen(false)}>
              <PanelLeftClose size={17} strokeWidth={1.7} />
            </button>
            <button className="icon-button mobile-sidebar-close" type="button" aria-label="Close sidebar" onClick={() => setMobileSidebarOpen(false)}>
              <X size={17} />
            </button>
          </div>

          <button className="new-chat-button" type="button" onClick={startNewChat}>
            <span className="new-chat-icon"><Plus size={17} strokeWidth={2.1} /></span>
            <span>New conversation</span>
            <kbd><Command size={11} /> K</kbd>
          </button>

          <label className="sidebar-search">
            <Search size={15} strokeWidth={1.8} />
            <input
              type="search"
              value={searchQuery}
              onChange={(event) => setSearchQuery(event.target.value)}
              placeholder="Search conversations"
              aria-label="Search conversations"
            />
            {searchQuery && <button type="button" aria-label="Clear search" onClick={() => setSearchQuery("")}><X size={13} /></button>}
          </label>

          <div className="history-header"><span>CHAT HISTORY</span><span className="history-count">{visibleChats.length || "—"}</span></div>
          <div className="history-list">
            {historyGroups.length ? historyGroups.map(([group, groupChats]) => (
              <section className="history-group" key={group}>
                <div className="history-group-title">{group}</div>
                {groupChats.map((chat) => (
                  <div className={`history-item${chat.id === activeChatId ? " history-item-active" : ""}`} key={chat.id}>
                    <button className="history-select" type="button" onClick={() => selectChat(chat.id)} title={chat.title}>
                      <MessageSquare size={15} strokeWidth={1.7} />
                      <span>{chat.title || "New conversation"}</span>
                    </button>
                    <button className="history-delete" type="button" aria-label={`Delete ${chat.title || "conversation"}`} title="Delete conversation" onClick={(event) => removeChat(event, chat.id)}>
                      <Trash2 size={14} />
                    </button>
                  </div>
                ))}
              </section>
            )) : (
              <div className="history-empty">
                <div className="history-empty-icon"><MessageSquare size={16} /></div>
                <span>{searchQuery ? "No matching chats" : "Your conversations will appear here"}</span>
                {!searchQuery && <small>Start a new chat whenever inspiration strikes.</small>}
              </div>
            )}
          </div>

          <div className="sidebar-bottom">
            <button className="engine-card" type="button" onClick={openSettings}>
              <span className={`engine-icon${connected ? " engine-online" : ""}`}>
                {connected ? <Wifi size={16} strokeWidth={1.9} /> : isChecking ? <LoaderCircle size={16} className="spin" /> : <WifiOff size={16} strokeWidth={1.8} />}
              </span>
              <span className="engine-copy">
                <strong>Local runtime</strong>
                <small>{connected ? "Ready for your models" : isChecking ? "Scanning for a server" : "Connect llama.cpp"}</small>
              </span>
              <span className={`status-dot ${connected ? "status-online" : isChecking ? "status-searching" : "status-offline"}`} />
            </button>

            <div className="sidebar-tools">
              <div className="theme-switcher" aria-label="Choose theme">
                <button type="button" className={theme === "light" ? "selected" : ""} onClick={() => setTheme("light")} aria-label="White theme" title="White theme"><Sun size={15} /></button>
                <button type="button" className={theme === "carbon" ? "selected" : ""} onClick={() => setTheme("carbon")} aria-label="Carbon black theme" title="Carbon black theme"><Moon size={15} /></button>
              </div>
              <button className="settings-button" type="button" onClick={openSettings}>
                <Settings2 size={16} strokeWidth={1.8} /><span>Settings</span>
              </button>
            </div>
            <div className="sidebar-footnote"><span className="local-lock">◈</span> Your models. Your space.</div>
          </div>
        </div>
      </aside>

      {mobileSidebarOpen && <button className="mobile-backdrop" type="button" aria-label="Close navigation" onClick={() => setMobileSidebarOpen(false)} />}

      <section className="main-panel">
        <header className="topbar">
          <div className="topbar-leading">
            <button className="icon-button sidebar-expand" type="button" aria-label="Open sidebar" title="Open sidebar" onClick={() => setSidebarOpen(true)}>
              <PanelLeftOpen size={18} strokeWidth={1.7} />
            </button>
            <button className="icon-button mobile-menu-button" type="button" aria-label="Open navigation" onClick={() => setMobileSidebarOpen(true)}>
              <PanelLeftOpen size={18} strokeWidth={1.7} />
            </button>
            <div className="conversation-breadcrumb">
              <span className="breadcrumb-kicker">RABIT <span>/</span> CHAT</span>
              <span className="breadcrumb-title">{activeChat?.title || "New conversation"}</span>
            </div>
          </div>
          <div className="topbar-actions">
            <button className="runtime-badge" type="button" onClick={openSettings} title="Connection settings">
              <span className={`status-dot ${connected ? "status-online" : isChecking ? "status-searching" : "status-offline"}`} />
              <span>{runtimeText}</span>
              <ChevronDown size={13} />
            </button>
            <div className="model-select-wrap">
              <button
                ref={modelButtonRef}
                className={`model-select${modelMenuOpen ? " model-select-open" : ""}`}
                type="button"
                onClick={() => setModelMenuOpen((open) => !open)}
                aria-haspopup="listbox"
                aria-expanded={modelMenuOpen}
              >
                <Cpu size={15} strokeWidth={1.8} />
                <span className="model-select-label">{currentModelLabel}</span>
                <ChevronDown size={14} className="model-chevron" />
              </button>
              {modelMenuOpen && (
                <div className="model-menu" ref={modelMenuRef} role="listbox" aria-label="Available models">
                  <div className="model-menu-heading"><span>AVAILABLE MODELS</span><span>{availableModels.length}</span></div>
                  {connected && availableModels.length ? availableModels.map((model) => (
                    <button
                      className={`model-option${model.id === selectedModel ? " model-option-selected" : ""}`}
                      key={model.id}
                      type="button"
                      role="option"
                      aria-selected={model.id === selectedModel}
                      onClick={() => { setSelectedModel(model.id); setModelMenuOpen(false); }}
                    >
                      <span className="model-option-icon"><Cpu size={15} /></span>
                      <span className="model-option-copy"><strong>{displayModelName(model)}</strong><small>{model.id}</small></span>
                      {model.id === selectedModel && <Check size={15} className="model-check" />}
                    </button>
                  )) : (
                    <div className="model-menu-empty">
                      <span className="model-empty-icon"><Server size={17} /></span>
                      <strong>No models found yet</strong>
                      <small>Start llama.cpp and Rabit will look again automatically.</small>
                      <button type="button" onClick={() => { setModelMenuOpen(false); openSettings(); }}>Configure server</button>
                    </div>
                  )}
                  <div className="model-menu-footer"><span className={`status-dot ${connected ? "status-online" : "status-offline"}`} />{connected ? connection?.baseUrl : "Auto-detecting local server"}</div>
                </div>
              )}
            </div>
          </div>
        </header>

        <main className={`conversation-scroller${messages.length ? " has-messages" : ""}`}>
          {!messages.length ? (
            <div className="welcome-layout">
              <div className="welcome-orbit" aria-hidden="true">
                <span className="orbit-ring orbit-ring-one" />
                <span className="orbit-ring orbit-ring-two" />
                <span className="orbit-spark orbit-spark-a"><Sparkles size={15} /></span>
                <span className="orbit-spark orbit-spark-b"><span /></span>
                <LogoMark large />
              </div>
              <div className="welcome-heading">
                <div className="eyebrow"><span className="eyebrow-dot" /> YOUR LOCAL AI WORKSPACE</div>
                <h1>Good ideas start<br /><span>with a question.</span></h1>
                <p>A clear space to think, explore, and create — powered by the models you run locally.</p>
              </div>

              {!connected ? (
                <div className="welcome-runtime">
                  <span className={`welcome-runtime-icon ${isChecking ? "runtime-icon-checking" : ""}`}>
                    {isChecking ? <LoaderCircle size={17} /> : <Server size={17} />}
                  </span>
                  <div className="welcome-runtime-copy">
                    <strong>{isChecking ? "Looking for your local model" : "Waiting for llama.cpp"}</strong>
                    <span>{isChecking ? "Rabit checks for a running server automatically." : "Start llama.cpp and your models will show up here."}</span>
                  </div>
                  <button type="button" onClick={openSettings}>Connection settings <span>↗</span></button>
                </div>
              ) : (
                <div className="welcome-connected"><span><Check size={13} /></span> Connected to your local runtime <i /> {availableModels.length} {availableModels.length === 1 ? "model" : "models"} ready</div>
              )}

              <div className="prompt-suggestions">
                {promptSuggestions.map((item, index) => (
                  <button className="prompt-card" type="button" key={item.label} onClick={() => fillPrompt(item.prompt)}>
                    <span className={`prompt-number prompt-number-${index + 1}`}>0{index + 1}</span>
                    <span className="prompt-card-label">{item.label}</span>
                    <span className="prompt-arrow">↗</span>
                  </button>
                ))}
              </div>
              <div className="welcome-footnote"><span className="tiny-lock">◈</span> Local inference, in your control <span className="footnote-dot" /> Chat history stays in this browser</div>
            </div>
          ) : (
            <div className="messages-column">
              <div className="conversation-date"><span /> A NEW THREAD <span /></div>
              {messages.map((message) => <MessageBubble key={message.id} message={message} modelName={message.model ? displayModelName({ id: message.model }) : selectedModel ? displayModelName(selectedModelInfo || { id: selectedModel }) : null} />)}
              <div ref={messagesEndRef} className="messages-end" />
            </div>
          )}
        </main>

        <footer className="composer-area">
          <div className="composer-wrap">
            {notice && <div className="composer-notice" role="status"><CircleAlert size={14} /><span>{notice}</span><button type="button" aria-label="Dismiss notice" onClick={() => setNotice("")}><X size={14} /></button></div>}
            <form className={`composer${sending ? " composer-generating" : ""}`} onSubmit={handleSubmit}>
              <textarea
                ref={textareaRef}
                rows={1}
                value={draft}
                onChange={(event) => {
                  setDraft(event.target.value);
                  setNotice("");
                  event.currentTarget.style.height = "auto";
                  event.currentTarget.style.height = `${Math.min(event.currentTarget.scrollHeight, 160)}px`;
                }}
                onKeyDown={handleTextareaKeyDown}
                placeholder={connected ? `Message ${displayModelName(selectedModelInfo || availableModels[0])}…` : "Start llama.cpp to begin a conversation…"}
                aria-label="Write a message"
                disabled={!connected || !selectedModel}
              />
              <div className="composer-bottom-row">
                <div className="composer-hint"><Sparkles size={13} /><span>Answers stream from your local model</span></div>
                <div className="composer-controls">
                  <span className="enter-hint"><kbd>↵</kbd> to send <span>·</span> <kbd>⇧ ↵</kbd> for a new line</span>
                  {sending ? (
                    <button className="send-button stop-button" type="button" onClick={() => abortControllerRef.current?.abort()} aria-label="Stop generating" title="Stop generating"><Square size={14} fill="currentColor" /></button>
                  ) : (
                    <button className="send-button" type="submit" disabled={!draft.trim() || !connected || !selectedModel} aria-label="Send message" title="Send message"><ArrowUp size={18} strokeWidth={2.2} /></button>
                  )}
                </div>
              </div>
            </form>
            <p className="composer-disclaimer">Rabit is a workspace for your local AI. Model responses may not always be accurate.</p>
          </div>
        </footer>
      </section>

      {settingsOpen && (
        <div className="settings-backdrop" role="presentation" onMouseDown={(event) => { if (event.target === event.currentTarget) setSettingsOpen(false); }}>
          <section className="settings-modal" role="dialog" aria-modal="true" aria-labelledby="settings-title">
            <div className="settings-header">
              <div className="settings-title-mark"><Settings2 size={17} /></div>
              <div><div className="settings-kicker">RABIT PREFERENCES</div><h2 id="settings-title">Settings</h2></div>
              <button className="icon-button settings-close" type="button" onClick={() => setSettingsOpen(false)} aria-label="Close settings"><X size={17} /></button>
            </div>

            <div className="settings-content">
              <section className="settings-section">
                <div className="settings-section-heading"><div><h3>Appearance</h3><p>Choose a look that feels right.</p></div></div>
                <div className="theme-options">
                  <button type="button" className={`theme-option${theme === "light" ? " theme-option-selected" : ""}`} onClick={() => setTheme("light")}>
                    <ThemePreview theme="light" />
                    <span className="theme-option-footer"><span className="theme-option-name"><Sun size={14} /> White</span>{theme === "light" && <Check size={15} />}</span>
                  </button>
                  <button type="button" className={`theme-option${theme === "carbon" ? " theme-option-selected" : ""}`} onClick={() => setTheme("carbon")}>
                    <ThemePreview theme="carbon" />
                    <span className="theme-option-footer"><span className="theme-option-name"><Moon size={14} /> Carbon black</span>{theme === "carbon" && <Check size={15} />}</span>
                  </button>
                </div>
              </section>

              <div className="settings-divider" />

              <form onSubmit={saveServerSettings}>
                <section className="settings-section server-section">
                  <div className="settings-section-heading server-heading">
                    <span className={`server-status-icon${connected ? " server-status-live" : ""}`}>{connected ? <Wifi size={16} /> : <Server size={16} />}</span>
                    <div><h3>Local AI connection</h3><p>Rabit discovers llama.cpp automatically.</p></div>
                    <button className="refresh-button" type="button" onClick={() => checkConnection(true)} disabled={isChecking} title="Check now" aria-label="Check connection now"><RefreshCw size={15} className={isChecking ? "spin" : ""} /></button>
                  </div>
                  <label className="field-label" htmlFor="server-url">Server address <span>OPTIONAL</span></label>
                  <input
                    id="server-url"
                    className="server-input"
                    type="url"
                    inputMode="url"
                    placeholder="Auto-detect · http://127.0.0.1:8080"
                    value={serverUrlInput}
                    onChange={(event) => setServerUrlInput(event.target.value)}
                  />
                  <p className="field-help">Leave blank to scan common local ports. For another address, enter a llama.cpp URL the Rabit server can reach, such as <code>http://127.0.0.1:8080</code>.</p>
                  <div className={`connection-detail${connected ? " connection-detail-live" : ""}`}>
                    <span className={`status-dot ${connected ? "status-online" : isChecking ? "status-searching" : "status-offline"}`} />
                    <div><strong>{runtimeText}</strong><small>{connected ? connection?.baseUrl : connection?.message || "Waiting for a local server"}</small></div>
                    {connected && <span className="connection-model-count">{availableModels.length} {availableModels.length === 1 ? "model" : "models"}</span>}
                  </div>
                  <div className="settings-model-list">
                    <div className="settings-model-list-heading"><span>DETECTED MODELS</span><span>{availableModels.length}</span></div>
                    {availableModels.length ? availableModels.map((model) => (
                      <button type="button" className="settings-model-item" key={model.id} onClick={() => setSelectedModel(model.id)}>
                        <Cpu size={14} /><span>{displayModelName(model)}</span>{selectedModel === model.id && <Check size={14} />}
                      </button>
                    )) : <div className="no-models-copy">Models appear here as soon as the server is ready.</div>}
                  </div>
                  <p className="settings-autodetect"><span className="autodetect-pulse" /> Auto-checking every 8 seconds <span>·</span> Ports 8080, 8081, 8000, 1234, 5000</p>
                </section>
                <div className="settings-actions">
                  <span>Changes are saved in this browser.</span>
                  <button className="save-settings-button" type="submit">Save changes <ArrowUp size={15} /></button>
                </div>
              </form>
            </div>
            <div className="settings-bottom-note"><span className="tiny-lock">◈</span> Your conversations stay in this browser.</div>
          </section>
        </div>
      )}
    </div>
  );
}
