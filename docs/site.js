/* ==========================================================================
   MawGram Living Scrollytelling Engine
   60fps damped scroll choreography: 3D hero lift, sticky 4-mode morph,
   ambient parallax, auto-cycling MD3E playground, active nav spy, count-up
   ========================================================================== */

(() => {
  const I18N = {
    ru: {
      nav_styles: "Стили",
      nav_features: "Возможности",
      nav_install: "Установка",
      nav_faq: "FAQ",
      nav_credits: "Исходники",
      nav_download: "Скачать",
      badge_text: "Форк exDesktop · GPL-3.0",
      hero_sub: "Настоящий Liquid Glass и Material Design 3 Expressive поверх полного функционала exDesktop, AyuGram и exteraGram.",
      hero_dl_win: "Скачать для Windows",
      hero_dl_unix: "Linux / macOS",
      meta_platforms: "Windows · Linux · macOS",
      scroll_cue: "Листайте, чтобы увидеть 4 режима в действии",
      zoom_hint: "Во весь экран",
      modes: [
        {
          id: "glass-md3e",
          num: "01 / 04",
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Полупрозрачное дымчатое стекло, размытый фон, парящие пузыри сообщений и мягкие блики."
        },
        {
          id: "md3e",
          num: "02 / 04",
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: разделение слоёв только тональными поверхностями, живые фигуры на фоне и 10-лепестковая навигация."
        },
        {
          id: "base-md3",
          num: "03 / 04",
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Спокойный скруглённый Material 3 стиль из беты 0.5 с нейтральной графитовой палитрой."
        },
        {
          id: "telegram",
          num: "04 / 04",
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Привычный классический Telegram Desktop со всеми инструментами MawGram, AyuGram и плагинами."
        }
      ],
      feat_kicker: "Возможности",
      feat_title: "Продумано до каждого пикселя",
      feat_sub: "Живая динамическая палитра, пружинные контролы, защита плагинов и полный комфорт на десктопе.",
      b1_title: "Liquid Glass и динамическая палитра MD3E",
      b1_lead: "Выберите любой акцентный цвет — все поверхности, пузыри, пружинные переключатели и волнистый слайдер перестроятся на лету.",
      play_msg: "Палитра пересчитана мгновенно ✨",
      b1_pills: ["Smooth Scrolling", "Глобальные анимации", "7 иконок приложения", "Окно звонка Glass"],
      b2_title: "Плагины и защита PluginGuard",
      b2_lead: "Локальная векторная модель проверяет каждый плагин до установки, а песочница ограничивает права доступа.",
      guard_safe: "Безопасно ✓",
      guard_score: "Vector score: 0.02",
      guard_sandbox: "Песочница: активна",
      b2_pills: [".plugin / .elyx / .eaf", "ИИ-портирование", "AI Chat [бета]"],
      b3_title: "Приватность и AyuGram",
      b3_lead: "Полный контроль над видимостью, историей сообщений и секретными данными.",
      priv_1: "Режим призрака",
      priv_2: "Удалённые и история правок",
      priv_3: "Streamer Mode и защита паролей",
      b4_title: "Сообщения и быстрый доступ",
      b4_lead: "Нижняя панель быстрых чатов, QuoteReply, перевод с сохранением форматирования и пересылка с других аккаунтов.",
      b4_pills: ["QuoteReply", "Макс. отложка", "Счётчик знаков"],
      b5_title: "Сеть, медиа и «Смешнявки»",
      b5_lead: "Встроенный tg-ws-proxy, ускорение загрузок, кружки из видео, MD3E-уведомления и бегающие коты.",
      cat_btn: "Запустить кота в окне",
      cat_btn_on: "Кот бежит!",
      b5_pills: ["tg-ws-proxy", "Локальный Premium", "SHA-256"],
      install_kicker: "Установка",
      install_title: "Готово за минуту",
      install_sub: "Установщик и портативная сборка для Windows, скрипт install.sh для Linux / macOS и сборка из исходников.",
      tab_win: "Windows",
      tab_unix: "Linux / macOS",
      tab_src: "Gentoo / Исходники",
      win_setup_title: "Установщик Windows",
      win_setup_desc: "Автоматическая установка и тихие автообновления поверх текущей папки без потери чатов и настроек.",
      win_setup_btn: "Скачать Setup",
      win_port_title: "Портативная сборка",
      win_port_desc: "Распакуйте и запускайте откуда угодно. Обновление с проверкой SHA-256 сохраняет tdata/, плагины и конфиг.",
      win_port_btn: "Скачать Portable",
      unix_flags_label: "Флаги:",
      unix_note: "install.sh скачивает последний релиз с GitHub, проверяет SHA-256 и при переустановке не трогает tdata/, extera_config.json и plugins/.",
      src_note: "Для Gentoo доступен пакет net-im/mawgram; для ручной сборки потребуются CMake 3.16+, Qt 6 и Python 3.11+.",
      copy: "Копировать",
      copied: "Скопировано",
      faq_kicker: "FAQ",
      faq_title: "Частые вопросы",
      faq: [
        {
          q: "Как переключить режим стиля (Glass + MD3E, MD3E, baseMD3, Telegram)?",
          a: "Откройте <b>Настройки → MawGram Glass &amp; MD3E</b>. Там можно мгновенно переключить любой из 4 режимов и выбрать акцентный цвет с автоматическим пересчётом тональной палитры."
        },
        {
          q: "Можно ли перенести tdata из Telegram Desktop или exDesktop?",
          a: "Да. Скопируйте папку <code>tdata/</code> рядом с <code>MawGram.exe</code> (в портативной сборке) или в рабочий каталог данных. Настройки самого MawGram хранятся отдельно в <code>extera_config.json</code>."
        },
        {
          q: "Безопасны ли автообновления? Не сотрутся ли мои чаты и плагины?",
          a: "Перед установкой обновления клиент проверяет контрольную сумму <code>SHA-256</code>. Портативное обновление и <code>install.sh</code> заменяют только бинарные файлы, не трогая <code>tdata/</code>, <code>extera_config.json</code>, <code>plugins/</code>, <code>log.txt</code> и <code>DebugLogs/</code>."
        },
        {
          q: "Как работают плагины и защита PluginGuard?",
          a: "MawGram развивает совместимый движок плагинов форматов <code>.plugin</code>, <code>.elyx</code> и <code>.eaf</code>. Каждый плагин проверяется локальной векторной моделью <b>PluginGuard</b>, а песочница и права доступа настраиваются глобально."
        }
      ],
      credits_kicker: "Open Source · GPL-3.0",
      credits_title: "Благодарности и исходный код",
      credits_sub: "MawGram — открытый форк exDesktop под лицензией GNU General Public License v3.0.",
      c1_desc: "Исходный код клиента (материнский проект)",
      c1_badge: "GPL-3.0 · Основа",
      c2_desc: "Базовый клиент (основа exDesktop)",
      c3_desc: "Функции и формат плагинов",
      c4_desc: "Примеры реализации для ПК",
      c5_desc: "Встроенный WebSocket-прокси",
      c6_desc: "Проверка плагинов и PluginGuard",
      foot_channel: "Канал",
      foot_chat: "Чат",
      foot_issues: "Issues",
      foot_note: "MawGram · GNU GPL v3.0 · форк exDesktop",
      lb_close: "Закрыть"
    },
    en: {
      nav_styles: "Styles",
      nav_features: "Features",
      nav_install: "Install",
      nav_faq: "FAQ",
      nav_credits: "Credits",
      nav_download: "Download",
      badge_text: "Fork of exDesktop · GPL-3.0",
      hero_sub: "True Liquid Glass and Material Design 3 Expressive built on top of exDesktop, AyuGram and exteraGram.",
      hero_dl_win: "Download for Windows",
      hero_dl_unix: "Linux / macOS",
      meta_platforms: "Windows · Linux · macOS",
      scroll_cue: "Scroll to experience all 4 UI styles",
      zoom_hint: "Fullscreen",
      modes: [
        {
          id: "glass-md3e",
          num: "01 / 04",
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Smoked translucent glass panels, blurred atmospheric wallpaper, floating message bubbles and soft specular highlights."
        },
        {
          id: "md3e",
          num: "02 / 04",
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: borderless tonal surfaces, animated background shapes and a 10-petal scalloped navigation tab."
        },
        {
          id: "base-md3",
          num: "03 / 04",
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Clean rounded Material 3 style from beta 0.5 with a calm neutral dark graphite palette."
        },
        {
          id: "telegram",
          num: "04 / 04",
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Classic Telegram Desktop look enhanced with all MawGram, AyuGram, Streamer Mode and plugin capabilities."
        }
      ],
      feat_kicker: "Features",
      feat_title: "Crafted down to every pixel",
      feat_sub: "Dynamic tonal palettes, tactile spring controls, local plugin protection and desktop-first polish.",
      b1_title: "Liquid Glass & dynamic MD3E palette",
      b1_lead: "Pick any accent color and watch tonal surfaces, bubbles, spring toggles and the squiggly slider adapt live.",
      play_msg: "Tonal palette updated live ✨",
      b1_pills: ["Smooth Scrolling", "Global animations", "7 app icons", "Glass call window"],
      b2_title: "Plugins & PluginGuard security",
      b2_lead: "A local vector model scans every plugin before installation while sandboxing keeps permissions under your control.",
      guard_safe: "Verified ✓",
      guard_score: "Vector score: 0.02",
      guard_sandbox: "Sandbox: active",
      b2_pills: [".plugin / .elyx / .eaf", "AI porting", "AI Chat [beta]"],
      b3_title: "Privacy & AyuGram",
      b3_lead: "Full control over visibility, message history and accidental secret pastes.",
      priv_1: "Ghost Mode",
      priv_2: "Deleted & edit history",
      priv_3: "Streamer Mode & secret guard",
      b4_title: "Messages & quick access",
      b4_lead: "Bottom quick chats bar, built-in QuoteReply, formatting-preserving translation and cross-account forwarding.",
      b4_pills: ["QuoteReply", "Max schedule", "Char counter"],
      b5_title: "Network, media & «Fun stuff»",
      b5_lead: "Built-in tg-ws-proxy, faster downloads, video circles from files, MD3E alerts and running cats.",
      cat_btn: "Run cat in showcase",
      cat_btn_on: "Cat running!",
      b5_pills: ["tg-ws-proxy", "Local Premium", "SHA-256"],
      install_kicker: "Install",
      install_title: "Ready in a minute",
      install_sub: "Installer and portable builds for Windows, one-line install.sh for Linux / macOS, or build from source.",
      tab_win: "Windows",
      tab_unix: "Linux / macOS",
      tab_src: "Gentoo / Source",
      win_setup_title: "Windows Installer",
      win_setup_desc: "Automatic setup with silent in-place updates that preserve all your sessions and settings.",
      win_setup_btn: "Download Setup",
      win_port_title: "Portable Archive",
      win_port_desc: "Extract and run anywhere. SHA-256 verified updates keep tdata/, plugins and config intact.",
      win_port_btn: "Download Portable",
      unix_flags_label: "Flags:",
      unix_note: "install.sh downloads the latest GitHub release, verifies SHA-256 and keeps tdata/, extera_config.json and plugins/ untouched.",
      src_note: "Gentoo users can install net-im/mawgram; manual builds require CMake 3.16+, Qt 6 and Python 3.11+.",
      copy: "Copy",
      copied: "Copied",
      faq_kicker: "FAQ",
      faq_title: "Common questions",
      faq: [
        {
          q: "How do I switch between UI modes (Glass + MD3E, MD3E, baseMD3, Telegram)?",
          a: "Open <b>Settings → MawGram Glass &amp; MD3E</b> to switch immediately between all 4 UI modes and pick an accent color with automatic tonal palette generation."
        },
        {
          q: "Is tdata compatible with Telegram Desktop and exDesktop?",
          a: "Yes. Copy your <code>tdata/</code> folder next to <code>MawGram.exe</code> (portable build) or into the data directory. MawGram settings are stored separately in <code>extera_config.json</code>."
        },
        {
          q: "Are auto-updates safe? Will my chats or plugins be wiped?",
          a: "Before applying an update, MawGram verifies the <code>SHA-256</code> digest. Portable updates and <code>install.sh</code> replace only the app files while keeping <code>tdata/</code>, <code>extera_config.json</code>, <code>plugins/</code>, <code>log.txt</code> and <code>DebugLogs/</code> intact."
        },
        {
          q: "How do plugins and PluginGuard work?",
          a: "MawGram develops a compatible plugin runtime for <code>.plugin</code>, <code>.elyx</code> and <code>.eaf</code> formats. Every plugin is scanned locally by <b>PluginGuard</b> before install with global sandboxing and permissions."
        }
      ],
      credits_kicker: "Open Source · GPL-3.0",
      credits_title: "Credits & source code",
      credits_sub: "MawGram is an open-source fork of exDesktop licensed under GNU General Public License v3.0.",
      c1_desc: "Client sources (parent project)",
      c1_badge: "GPL-3.0 · Parent",
      c2_desc: "Upstream base client (foundation of exDesktop)",
      c3_desc: "Features and plugin format",
      c4_desc: "Desktop implementation references",
      c5_desc: "Built-in WebSocket proxy",
      c6_desc: "Plugin security & PluginGuard",
      foot_channel: "Channel",
      foot_chat: "Chat",
      foot_issues: "Issues",
      foot_note: "MawGram · GNU GPL v3.0 · fork of exDesktop",
      lb_close: "Close"
    }
  };

  const PALETTE_KEYS = ["mauve", "peach", "sky", "sage", "orchid"];
  const PALETTES = {
    mauve:  { accent: "#cbb5bd", surface: "#221d1f", bubble: "#45373d", on: "#1f1519" },
    peach:  { accent: "#ffb59e", surface: "#241b19", bubble: "#563226", on: "#3f170b" },
    sky:    { accent: "#9bc4ff", surface: "#1a2029", bubble: "#2a3e5e", on: "#0b2242" },
    sage:   { accent: "#b8d49c", surface: "#1c2119", bubble: "#354728", on: "#1c2d0e" },
    orchid: { accent: "#dfbee8", surface: "#211c24", bubble: "#483350", on: "#2b1633" }
  };

  let lang = localStorage.getItem("maw_lang") || ((navigator.language || "ru").toLowerCase().startsWith("ru") ? "ru" : "en");
  let theme = localStorage.getItem("maw_v4_theme") || "dark";
  let activeMode = 0;
  let userPickedPalette = false;
  let paletteTimer = null;

  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const reducedMotion = () => window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  function withViewTransition(fn) {
    if (document.startViewTransition && !reducedMotion()) {
      document.startViewTransition(fn);
    } else {
      fn();
    }
  }

  function applyTheme(t) {
    theme = t;
    document.documentElement.dataset.theme = t;
    localStorage.setItem("maw_v4_theme", t);
    $("#icon-sun").style.display = t === "dark" ? "block" : "none";
    $("#icon-moon").style.display = t === "light" ? "block" : "none";
  }

  /* ---- Mode switching (used both by sticky scroll choreography & dock clicks) ---- */
  function setActiveMode(idx, animateCaption = true) {
    const m = I18N[lang].modes[idx];
    const changed = idx !== activeMode;
    activeMode = idx;

    document.documentElement.dataset.mode = m.id;
    $$(".stage-slide").forEach((img, i) => img.classList.toggle("is-active", i === idx));
    $$(".mode-btn").forEach((b, i) => b.setAttribute("aria-selected", String(i === idx)));
    $("#stage-badge-num").textContent = m.num;
    $("#stage-badge-name").textContent = m.name;

    const cap = $("#mode-caption");
    if (changed && animateCaption && !reducedMotion()) {
      cap.classList.add("swapping");
      setTimeout(() => {
        cap.textContent = m.desc;
        cap.classList.remove("swapping");
      }, 140);
    } else {
      cap.textContent = m.desc;
    }
  }

  /* ---- Living 60fps Damped Scrollytelling Engine ---- */
  function initScrollChoreography() {
    const root = document.documentElement;
    const navbar = $("#navbar");
    const hero = $("#top");
    const track = $("#styles");
    const shell = $("#window-shell");
    const navLinks = $$(".nav-links a");
    const spySections = ["styles", "features", "install", "faq", "credits"]
      .map(id => document.getElementById(id))
      .filter(Boolean);

    let smoothY = window.scrollY;
    let rafId = null;

    function tick() {
      const targetY = window.scrollY;
      smoothY += (targetY - smoothY) * (reducedMotion() ? 1 : 0.16);
      if (Math.abs(targetY - smoothY) < 0.25) smoothY = targetY;

      const docH = Math.max(1, document.documentElement.scrollHeight - window.innerHeight);
      const globalP = clamp(smoothY / docH, 0, 1);

      // 1. Top navbar compact + progress hairline + ambient backdrop parallax
      navbar.classList.toggle("scrolled", smoothY > 36);
      root.style.setProperty("--scroll-p", globalP.toFixed(4));
      if (!reducedMotion()) {
        root.style.setProperty("--bg-y", `${(-globalP * 90).toFixed(1)}px`);
        root.style.setProperty("--bg-scale", (1.08 + globalP * 0.06).toFixed(3));
        root.style.setProperty("--aura-shift", `${(Math.sin(globalP * Math.PI * 2) * 14).toFixed(1)}%`);

        // 2. Hero depth recede as you scroll into the showcase
        const heroP = clamp(smoothY / 420, 0, 1);
        hero.style.setProperty("--hero-y", `${(-heroP * 32).toFixed(1)}px`);
        hero.style.setProperty("--hero-s", (1 - heroP * 0.045).toFixed(4));
        hero.style.setProperty("--hero-o", (1 - heroP * 0.65).toFixed(3));
      }

      // 3. Sticky 4-Mode App Showcase choreography (desktop)
      const isDesktopSticky = window.innerWidth > 760 && !reducedMotion();
      if (isDesktopSticky && track) {
        const rect = track.getBoundingClientRect();
        const scrollable = Math.max(1, track.offsetHeight - window.innerHeight);
        // Entrance progress before sticking (tilts window from 11deg upright to 0deg!)
        const enterP = clamp((window.innerHeight - rect.top) / (window.innerHeight * 0.85), 0, 1);
        const rx = (1 - enterP) * 10.5;
        const sc = 0.92 + enterP * 0.08;
        shell.style.setProperty("--win-rx", `${rx.toFixed(2)}deg`);
        shell.style.setProperty("--win-s", sc.toFixed(4));

        // Progress through the sticky track [0..1]
        const rawP = clamp(-rect.top / scrollable, 0, 1);
        root.style.setProperty("--story-p", Math.max(0.06, rawP).toFixed(4));
        shell.style.setProperty("--sheen-x", `${(-55 + rawP * 110).toFixed(1)}%`);

        if (rect.top <= 120 && rect.bottom >= window.innerHeight * 0.45) {
          const modeIdx = Math.min(3, Math.floor(rawP * 4));
          if (modeIdx !== activeMode) setActiveMode(modeIdx, true);
        }
      }

      // 4. Active navbar link spy
      let currentId = "";
      const marker = window.innerHeight * 0.34;
      for (const sec of spySections) {
        const r = sec.getBoundingClientRect();
        if (r.top <= marker && r.bottom >= marker * 0.4) {
          currentId = sec.id;
        }
      }
      navLinks.forEach(a => {
        a.classList.toggle("active", a.getAttribute("href") === `#${currentId}`);
      });

      if (Math.abs(targetY - smoothY) >= 0.25) {
        rafId = requestAnimationFrame(tick);
      } else {
        rafId = null;
      }
    }

    function onScroll() {
      if (!rafId) rafId = requestAnimationFrame(tick);
    }

    window.addEventListener("scroll", onScroll, { passive: true });
    window.addEventListener("resize", onScroll, { passive: true });
    tick();
  }

  /* ---- Native <dialog> Lightbox ---- */
  function openLightbox(idx) {
    const m = I18N[lang].modes[idx];
    const dlg = $("#lightbox");
    $("#lb-img").src = m.img;
    $("#lb-title").textContent = m.name;
    dlg.dataset.idx = String(idx);
    if (!dlg.open) dlg.showModal();
  }

  function stepLightbox(delta) {
    const dlg = $("#lightbox");
    const cur = Number(dlg.dataset.idx || activeMode);
    openLightbox((cur + delta + 4) % 4);
  }

  /* ---- Live MD3E Playground (auto-cycles smoothly when visible!) ---- */
  function applyPlaygroundPalette(key) {
    const p = PALETTES[key];
    if (!p) return;
    const root = document.documentElement.style;
    root.setProperty("--play-accent", p.accent);
    root.setProperty("--play-surface", p.surface);
    root.setProperty("--play-bubble", p.bubble);
    root.setProperty("--play-on-accent", p.on);
    $$(".swatch").forEach(b => b.setAttribute("aria-pressed", String(b.dataset.palette === key)));
  }

  function startPlaygroundAutoCycle() {
    if (reducedMotion() || paletteTimer) return;
    let idx = 0;
    paletteTimer = setInterval(() => {
      if (userPickedPalette) {
        clearInterval(paletteTimer);
        paletteTimer = null;
        return;
      }
      idx = (idx + 1) % PALETTE_KEYS.length;
      applyPlaygroundPalette(PALETTE_KEYS[idx]);
    }, 2600);
  }

  /* ---- Smooth Count-Up Animation for Live GitHub Numbers ---- */
  function animateNumber(el, target, prefix = "", suffix = "") {
    if (!el) return;
    if (reducedMotion()) {
      el.textContent = `${prefix}${target}${suffix}`;
      return;
    }
    const start = performance.now();
    const dur = 950;
    function step(now) {
      const t = clamp((now - start) / dur, 0, 1);
      const eased = 1 - Math.pow(1 - t, 3);
      el.textContent = `${prefix}${Math.round(target * eased)}${suffix}`;
      if (t < 1) requestAnimationFrame(step);
    }
    requestAnimationFrame(step);
  }

  /* ---- Language ---- */
  function applyLang(l) {
    lang = l;
    localStorage.setItem("maw_lang", l);
    document.documentElement.lang = l;
    const d = I18N[l];

    $("#lang-label").textContent = l === "ru" ? "EN" : "RU";

    $$("[data-i18n]").forEach(el => {
      const k = el.dataset.i18n;
      if (d[k] !== undefined) el.textContent = d[k];
    });

    for (const n of [1, 2, 4, 5]) {
      const box = $(`#b${n}-pills`);
      if (box && d[`b${n}_pills`]) {
        box.innerHTML = d[`b${n}_pills`].map(t => `<span>${t}</span>`).join("");
      }
    }

    const catBtn = $("#cat-toggle");
    if (catBtn) {
      const on = catBtn.getAttribute("aria-pressed") === "true";
      $("#cat-label").textContent = on ? d.cat_btn_on : d.cat_btn;
    }

    const faqEl = $("#faq-sheet");
    if (faqEl) {
      const openIdx = $$(".faq-details", faqEl).findIndex(el => el.open);
      const activeFaq = openIdx >= 0 ? openIdx : 0;
      faqEl.innerHTML = d.faq.map((item, idx) => `
        <details class="faq-details" name="maw-faq" ${idx === activeFaq ? "open" : ""}>
          <summary>
            <span>${item.q}</span>
            <span class="faq-plus" aria-hidden="true">
              <svg viewBox="0 -960 960 960"><path d="M440-440H200v-80h240v-240h80v240h240v80H520v240h-80v-240Z"/></svg>
            </span>
          </summary>
          <p class="faq-answer">${item.a}</p>
        </details>
      `).join("");
    }

    setActiveMode(activeMode, false);
  }

  function updateUnixCmd() {
    const base = "curl -fsSL https://raw.githubusercontent.com/mawwki/MawGram/main/install.sh | sh";
    const flags = $$(".flag-chip[aria-pressed='true']").map(b => b.dataset.flag);
    $("#unix-cmd").textContent = flags.length ? `${base} -s -- ${flags.join(" ")}` : base;
  }

  function wireCopy(btnSel, codeSel) {
    const btn = $(btnSel);
    if (!btn) return;
    btn.addEventListener("click", async () => {
      const text = $(codeSel).textContent.trim();
      try { await navigator.clipboard.writeText(text); } catch {}
      btn.textContent = I18N[lang].copied;
      setTimeout(() => { btn.textContent = I18N[lang].copy; }, 1500);
    });
  }

  async function hydrateGitHub() {
    try {
      const [repoRes, relRes] = await Promise.all([
        fetch("https://api.github.com/repos/mawwki/MawGram"),
        fetch("https://api.github.com/repos/mawwki/MawGram/releases")
      ]);
      if (repoRes.ok) {
        const repo = await repoRes.json();
        if (typeof repo.stargazers_count === "number") {
          const el = $("#meta-stars");
          el.hidden = false;
          animateNumber(el, repo.stargazers_count, "★ ");
        }
      }
      if (relRes.ok) {
        const releases = await relRes.json();
        if (Array.isArray(releases) && releases.length > 0) {
          const latest = releases[0];
          if (latest.tag_name) $("#badge-version").textContent = latest.tag_name;
          let dl = 0;
          releases.forEach(r => (r.assets || []).forEach(a => { dl += a.download_count || 0; }));
          if (dl > 0) {
            const dlEl = $("#meta-downloads");
            dlEl.hidden = false;
            animateNumber(dlEl, dl, "", " ↓");
          }
          const setup = (latest.assets || []).find(a => /setup.*\.exe$/i.test(a.name));
          const portable = (latest.assets || []).find(a => /portable.*\.zip$/i.test(a.name));
          if (setup) {
            $("#hero-dl-win").href = setup.browser_download_url;
            $("#dl-win-setup").href = setup.browser_download_url;
            if (setup.size) $("#setup-meta").textContent = `${setup.name} · ${(setup.size / 1048576).toFixed(1)} MB · SHA-256`;
          }
          if (portable) {
            $("#dl-win-portable").href = portable.browser_download_url;
            if (portable.size) $("#port-meta").textContent = `${portable.name} · ${(portable.size / 1048576).toFixed(1)} MB · SHA-256`;
          }
        }
      }
    } catch {}
  }

  function initSpotlight() {
    if (reducedMotion()) return;
    $$(".bento-card").forEach(card => {
      card.addEventListener("pointermove", e => {
        const r = card.getBoundingClientRect();
        card.style.setProperty("--mx", `${(e.clientX - r.left).toFixed(1)}px`);
        card.style.setProperty("--my", `${(e.clientY - r.top).toFixed(1)}px`);
      });
    });
  }

  function initReveal() {
    const els = $$(".reveal");
    if (!("IntersectionObserver" in window)) {
      els.forEach(e => e.classList.add("is-visible"));
      return;
    }
    const io = new IntersectionObserver(entries => {
      entries.forEach(ent => {
        if (ent.isIntersecting) {
          ent.target.classList.add("is-visible");
          if (ent.target.id === "bento-md3") startPlaygroundAutoCycle();
          io.unobserve(ent.target);
        }
      });
    }, { threshold: 0.14 });
    els.forEach(e => io.observe(e));
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyTheme(theme);
    applyPlaygroundPalette("mauve");
    applyLang(lang);
    initScrollChoreography();
    initSpotlight();
    initReveal();
    hydrateGitHub();

    $("#theme-toggle").addEventListener("click", () => {
      withViewTransition(() => applyTheme(theme === "dark" ? "light" : "dark"));
    });
    $("#lang-toggle").addEventListener("click", () => {
      withViewTransition(() => applyLang(lang === "ru" ? "en" : "ru"));
    });

    // Clicking a mode button either scrolls smoothly to that chapter in the sticky track (desktop) or switches directly (mobile)
    $$(".mode-btn").forEach((btn, idx) => {
      btn.addEventListener("click", () => {
        setActiveMode(idx, true);
        const track = $("#styles");
        if (window.innerWidth > 760 && !reducedMotion() && track) {
          const trackTop = track.getBoundingClientRect().top + window.scrollY;
          const scrollable = Math.max(1, track.offsetHeight - window.innerHeight);
          const targetScroll = trackTop + scrollable * ((idx + 0.15) / 4);
          window.scrollTo({ top: targetScroll, behavior: "smooth" });
        }
      });
    });

    $("#window-viewport").addEventListener("click", () => openLightbox(activeMode));
    $("#window-zoom-btn").addEventListener("click", e => {
      e.stopPropagation();
      openLightbox(activeMode);
    });

    const dlg = $("#lightbox");
    $("#lb-close").addEventListener("click", () => dlg.close());
    $("#lb-prev").addEventListener("click", () => stepLightbox(-1));
    $("#lb-next").addEventListener("click", () => stepLightbox(1));
    dlg.addEventListener("click", e => { if (e.target === dlg) dlg.close(); });
    dlg.addEventListener("keydown", e => {
      if (e.key === "ArrowLeft") stepLightbox(-1);
      if (e.key === "ArrowRight") stepLightbox(1);
    });

    // Playground swatches & spring toggle
    $$(".swatch").forEach(b => b.addEventListener("click", () => {
      userPickedPalette = true;
      applyPlaygroundPalette(b.dataset.palette);
    }));
    const springToggle = $("#spring-toggle");
    springToggle.addEventListener("click", () => {
      const checked = springToggle.getAttribute("aria-checked") === "true";
      springToggle.setAttribute("aria-checked", String(!checked));
    });

    // Cute running cat Easter egg toggle
    $("#cat-toggle").addEventListener("click", () => {
      const btn = $("#cat-toggle");
      const active = btn.getAttribute("aria-pressed") !== "true";
      btn.setAttribute("aria-pressed", String(active));
      $("#cat-runner").classList.toggle("active", active);
      $("#cat-label").textContent = active ? I18N[lang].cat_btn_on : I18N[lang].cat_btn;
      if (active) $("#styles").scrollIntoView({ behavior: "smooth", block: "start" });
    });

    $$(".os-tab").forEach(tab => {
      tab.addEventListener("click", () => {
        const target = tab.dataset.os;
        $$(".os-tab").forEach(t => t.setAttribute("aria-selected", String(t === tab)));
        $$(".os-panel").forEach(p => { p.hidden = p.dataset.os !== target; });
      });
    });

    $$(".flag-chip").forEach(chip => {
      chip.addEventListener("click", () => {
        chip.setAttribute("aria-pressed", String(chip.getAttribute("aria-pressed") !== "true"));
        updateUnixCmd();
      });
    });
    updateUnixCmd();

    wireCopy("#copy-unix", "#unix-cmd");
    wireCopy("#copy-gentoo", "#gentoo-cmd");
  });
})();
