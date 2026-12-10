/* ==========================================================================
   MawGram Liquid Glass + MD3E Interactive Controller
   ========================================================================== */

(() => {
  const I18N = {
    ru: {
      nav_styles: "Стили",
      nav_features: "Возможности",
      nav_install: "Установка",
      nav_faq: "FAQ",
      nav_credits: "Исходный код",
      nav_download: "Скачать",
      hero_eyebrow: "Форк exDesktop · GPL-3.0",
      hero_tagline: "Liquid Glass, MD3E и весь функционал exDesktop.",
      hero_dl_win: "Скачать для Windows",
      hero_dl_unix: "Linux / macOS",
      bubble_sub: "был(а) недавно",
      bubble_in1: "Какой режим стиля в MawGram сейчас самый красивый?",
      bubble_reply_title: "MawGram",
      bubble_reply_text: "Glass + MD3E · прозрачное стекло",
      bubble_out1: "Liquid Glass поверх живого фона с мягким блюром и плавными анимациями ✨",
      bubble_in2: "И плагины с tg-ws-proxy работают из коробки?",
      bubble_out2: "Да — PluginGuard, AyuGram и автообновления уже внутри.",
      bubble_input: "Сообщение...",
      bar_releases: "Релизы",
      bar_stars: "Звёзды",
      bar_exdesktop: "exDesktop",
      bar_license: "GPL-3.0",
      hl_title: "Главное в MawGram",
      hl_row1: "4 режима стиля: Glass + MD3E, MD3E, baseMD3 и классический Telegram",
      hl_row2: "Плавные анимации, 7 иконок приложения, панель быстрых чатов, «Смешнявки» и «Кот-почтальон»",
      hl_row3: "Весь функционал exDesktop, AyuGram, exteraGram, AI Chat и защита плагинов PluginGuard",
      styles_title: "Скриншоты и режимы стиля",
      styles_pill: "4 режима · клик для увеличения",
      zoom_hint: "Открыть в полном размере",
      modes: [
        {
          id: "glass-md3e",
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Прозрачное стекло поверх живого фона, плавающие пузыри сообщений и мягкий блюр панелей."
        },
        {
          id: "md3e",
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: тональные поверхности без 1px-обводок, анимированные фигуры на фоне и 10-лепестковая «печенька» навигации."
        },
        {
          id: "base-md3",
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Чистый скруглённый Material 3 стиль из беты 0.5 со спокойными нейтральными карточками."
        },
        {
          id: "telegram",
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Привычный интерфейс Telegram Desktop со всеми возможностями MawGram, AyuGram, Streamer Mode и плагинами."
        }
      ],
      f1_title: "Визуал",
      f1_items: [
        "Liquid Glass и Material Design 3 Expressive",
        "Smooth Scrolling и глобальная система анимаций",
        "7 иконок приложения, кастомный UI и splash screen",
        "Динамическая тональная палитра из акцентного цвета"
      ],
      f2_title: "Сообщения",
      f2_items: [
        "Панель быстрых действий и встроенный QuoteReply",
        "Нижняя панель быстрых чатов и пересылка с других аккаунтов",
        "Перевод сообщений с сохранением форматирования",
        "Отложенная отправка на максимальный срок"
      ],
      f3_title: "Ввод и медиа",
      f3_items: [
        "Вычисления в поле ввода и счётчик символов",
        "Избранные и локальные премиум-эмодзи",
        "Создание видеокружков из обычных видео",
        "Локальные функции Telegram Premium"
      ],
      f4_title: "Приватность",
      f4_items: [
        "Режим призрака, удалённые сообщения и история правок",
        "Без лимита аккаунтов и снятие ограничений Telegram",
        "Streamer Mode, скрытие номера и предупреждение о секретах",
        "ID пользователей, дата регистрации и скрытые участники"
      ],
      f5_title: "Сеть и уведомления",
      f5_items: [
        "Встроенный tg-ws-proxy для Windows и ускорение загрузок",
        "Плавные MD3E-уведомления и «Кот-почтальон»",
        "Окно звонка Liquid Glass и кастомный звук уведомлений",
        "Автообновления с проверкой SHA-256 и синхронизация пресетов"
      ],
      f6_title: "Плагины и ИИ",
      f6_items: [
        "Форматы .plugin / .elyx / .eaf (в активной доработке)",
        "Локальная песочница и глобальная настройка прав",
        "Векторная модель PluginGuard и блокировщик угроз",
        "ИИ-помощник портирования плагинов и AI Chat [бета]"
      ],
      install_title: "Установка MawGram",
      install_pill: "SHA-256 · автообновления",
      tab_win: "Windows",
      tab_unix: "Linux / macOS",
      tab_src: "Gentoo / Исходники",
      win_setup_title: "Установщик Windows",
      win_setup_desc: "Автоматическая установка и тихие обновления прямо поверх текущей папки без потери данных.",
      win_setup_btn: "Скачать Setup",
      win_port_title: "Портативная сборка",
      win_port_desc: "Распакуй и запускай. Автообновление с проверкой SHA-256 сохраняет tdata/, плагины и конфиг.",
      win_port_btn: "Скачать Portable",
      unix_flags_label: "Флаги:",
      unix_note: "Скрипт install.sh скачивает последний релиз с GitHub, проверяет SHA-256 и при переустановке сохраняет tdata/, extera_config.json и plugins/.",
      copy: "Копировать",
      copied: "Скопировано!",
      src_note: "Для Gentoo доступна установка через emerge net-im/mawgram; для ручной сборки из исходников потребуются CMake, Qt 6 и Python 3.11+.",
      faq_title: "Частые вопросы",
      faq_pill: "4 ответа",
      faq: [
        {
          q: "Как переключить режим стиля (Glass + MD3E, MD3E, baseMD3, Telegram)?",
          a: "Откройте <b>Настройки → MawGram Glass &amp; MD3E</b> — там можно мгновенно переключить любой из 4 режимов интерфейса и выбрать акцентный цвет с автоматической пересборкой тональной палитры Material 3 Expressive."
        },
        {
          q: "Можно ли перенести tdata из Telegram Desktop или exDesktop?",
          a: "Да. Просто скопируйте папку <code>tdata/</code> рядом с <code>MawGram.exe</code> (в портативной сборке) или в рабочий каталог данных. Настройки самого MawGram хранятся отдельно в <code>extera_config.json</code>."
        },
        {
          q: "Безопасны ли автообновления? Не сотрутся ли мои чаты и плагины?",
          a: "Перед установкой обновления клиент проверяет контрольную сумму <code>SHA-256</code>. Портативное обновление и <code>install.sh</code> обновляют только бинарные файлы, не трогая <code>tdata/</code>, <code>extera_config.json</code>, <code>plugins/</code>, <code>log.txt</code> и <code>DebugLogs/</code>."
        },
        {
          q: "Как работают плагины и защита PluginGuard?",
          a: "MawGram развивает совместимый движок плагинов форматов <code>.plugin</code>, <code>.elyx</code> и <code>.eaf</code>. Каждый плагин проверяется локальной векторной моделью <b>PluginGuard</b>, а песочница и права доступа настраиваются глобально."
        }
      ],
      credits_title: "Благодарности и исходный код",
      credits_pill: "GPL-3.0",
      c1_desc: "Исходный код клиента (материнский проект)",
      c1_pill: "GPL-3.0 · Основа",
      c2_desc: "Базовый клиент (основа exDesktop)",
      c3_desc: "Функции и формат плагинов",
      c4_desc: "Примеры реализации для компьютера",
      c5_desc: "Встроенный WebSocket-прокси",
      c6_desc: "Проверка плагинов и модель PluginGuard",
      comm_channel: "Канал MawGram",
      comm_chat: "Чат MawGram",
      comm_bug: "Сообщить о баге",
      footer_repo: "Репозиторий",
      footer_note: "MawGram — свободное ПО под лицензией GNU GPL v3.0 · форк exDesktop.",
      lb_close: "Закрыть"
    },
    en: {
      nav_styles: "Styles",
      nav_features: "Features",
      nav_install: "Install",
      nav_faq: "FAQ",
      nav_credits: "Credits",
      nav_download: "Download",
      hero_eyebrow: "Fork of exDesktop · GPL-3.0",
      hero_tagline: "Liquid Glass, MD3 Expressive & all of exDesktop.",
      hero_dl_win: "Download for Windows",
      hero_dl_unix: "Linux / macOS",
      bubble_sub: "last seen recently",
      bubble_in1: "Which MawGram UI mode looks best right now?",
      bubble_reply_title: "MawGram",
      bubble_reply_text: "Glass + MD3E · translucent glass",
      bubble_out1: "Liquid Glass over an atmospheric backdrop with frosted blur and spring animations ✨",
      bubble_in2: "Do plugins and tg-ws-proxy work out of the box?",
      bubble_out2: "Yes — PluginGuard, AyuGram and SHA-256 auto-updates are built right in.",
      bubble_input: "Message...",
      bar_releases: "Releases",
      bar_stars: "Stars",
      bar_exdesktop: "exDesktop",
      bar_license: "GPL-3.0",
      hl_title: "Highlights",
      hl_row1: "4 UI modes: Glass + MD3E, MD3E, baseMD3 and classic Telegram",
      hl_row2: "Smooth animations, 7 app icons, quick chats bar, «Fun stuff» & «Cat messenger»",
      hl_row3: "Full exDesktop, AyuGram & exteraGram features, AI Chat & PluginGuard protection",
      styles_title: "Screenshots & UI modes",
      styles_pill: "4 styles · click to zoom",
      zoom_hint: "Open full resolution",
      modes: [
        {
          id: "glass-md3e",
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Translucent glass surfaces over an atmospheric wallpaper, floating message bubbles and soft frosted blur."
        },
        {
          id: "md3e",
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: borderless tonal elevation, animated background shapes and a 10-petal scalloped active tab."
        },
        {
          id: "base-md3",
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Clean rounded Material 3 look from beta 0.5 with calm neutral dark cards."
        },
        {
          id: "telegram",
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Classic Telegram Desktop interface enhanced with all MawGram, AyuGram, Streamer Mode and plugin features."
        }
      ],
      f1_title: "Appearance",
      f1_items: [
        "Liquid Glass & Material Design 3 Expressive",
        "Smooth Scrolling & global animation system",
        "7 app icons, custom UI icons & splash screen",
        "Dynamic tonal palette generated from your accent color"
      ],
      f2_title: "Messages",
      f2_items: [
        "Quick actions bar & built-in QuoteReply",
        "Bottom quick chats bar & cross-account forwarding",
        "Translation preserving rich message formatting",
        "Max-period scheduled posts for channel editors"
      ],
      f3_title: "Input & media",
      f3_items: [
        "Inline math expressions & live character counter",
        "Favorite & local premium emoji",
        "Create video messages from regular video files",
        "Local Telegram Premium capabilities"
      ],
      f4_title: "Privacy",
      f4_items: [
        "Ghost mode, saved deleted messages & edit history",
        "Unlimited accounts & removal of client restrictions",
        "Streamer Mode, phone hiding & secret paste warnings",
        "User IDs, registration date & hidden group members"
      ],
      f5_title: "Network & alerts",
      f5_items: [
        "Built-in tg-ws-proxy & faster downloads / uploads",
        "Smooth MD3E notifications & «Cat messenger»",
        "Liquid Glass call window & custom alert sounds",
        "SHA-256 verified auto-updates & cloud preset sync"
      ],
      f6_title: "Plugins & AI",
      f6_items: [
        ".plugin / .elyx / .eaf plugin runtime (WIP)",
        "Local sandbox & global permission management",
        "PluginGuard vector security model & blocker",
        "AI plugin porting helper & AI Chat [beta]"
      ],
      install_title: "Install MawGram",
      install_pill: "SHA-256 · auto-updates",
      tab_win: "Windows",
      tab_unix: "Linux / macOS",
      tab_src: "Gentoo / Source",
      win_setup_title: "Windows Installer",
      win_setup_desc: "One-click setup with silent in-place auto-updates that keep your sessions and config safe.",
      win_setup_btn: "Download Setup",
      win_port_title: "Portable Archive",
      win_port_desc: "Extract and run anywhere. SHA-256 verified updater preserves tdata/, plugins and config.",
      win_port_btn: "Download Portable",
      unix_flags_label: "Flags:",
      unix_note: "install.sh fetches the latest GitHub release, verifies its SHA-256 digest and keeps tdata/, extera_config.json and plugins/ intact on reinstall.",
      copy: "Copy",
      copied: "Copied!",
      src_note: "Gentoo users can run emerge net-im/mawgram; building manually from source requires CMake, Qt 6 and Python 3.11+.",
      faq_title: "FAQ",
      faq_pill: "4 answers",
      faq: [
        {
          q: "How do I switch between UI modes (Glass + MD3E, MD3E, baseMD3, Telegram)?",
          a: "Open <b>Settings → MawGram Glass &amp; MD3E</b> to switch instantaneously between all 4 UI modes and choose an accent color with automatic Material 3 Expressive tonal palette generation."
        },
        {
          q: "Is tdata compatible with Telegram Desktop and exDesktop?",
          a: "Yes. Copy your <code>tdata/</code> folder next to <code>MawGram.exe</code> (portable build) or into the application data folder. MawGram settings live separately in <code>extera_config.json</code>."
        },
        {
          q: "Are auto-updates safe? Will my chats or plugins be wiped?",
          a: "Before applying an update, MawGram verifies the <code>SHA-256</code> checksum. Portable updates and <code>install.sh</code> replace only the app binaries while keeping <code>tdata/</code>, <code>extera_config.json</code>, <code>plugins/</code>, <code>log.txt</code> and <code>DebugLogs/</code> intact."
        },
        {
          q: "How do plugins and PluginGuard work?",
          a: "MawGram runs a plugin engine targeting <code>.plugin</code>, <code>.elyx</code> and <code>.eaf</code> formats. Every plugin is scanned by the local <b>PluginGuard</b> vector model before installation, with global sandboxing and permission controls."
        }
      ],
      credits_title: "Credits & upstream",
      credits_pill: "GPL-3.0",
      c1_desc: "Client sources (parent project)",
      c1_pill: "GPL-3.0 · Parent",
      c2_desc: "Upstream base client (foundation of exDesktop)",
      c3_desc: "Features and plugin format",
      c4_desc: "Desktop implementation references",
      c5_desc: "Built-in WebSocket proxy",
      c6_desc: "Plugin security & PluginGuard model",
      comm_channel: "Telegram Channel",
      comm_chat: "Community Chat",
      comm_bug: "Report a Bug",
      footer_repo: "Repository",
      footer_note: "MawGram is free software under GNU GPL v3.0 · a fork of exDesktop.",
      lb_close: "Close"
    }
  };

  let lang = localStorage.getItem("maw_lang") || ((navigator.language || "ru").toLowerCase().startsWith("ru") ? "ru" : "en");
  let theme = localStorage.getItem("maw_glass_theme") || "dark";
  let accent = localStorage.getItem("maw_glass_accent") || "rain";
  let activeMode = 0;
  let typewriterTimer = null;

  const $ = (sel, root = document) => root.querySelector(sel);
  const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

  /* ---- Rainy City Bokeh Canvas Backdrop ---- */
  function initRainBokeh() {
    const canvas = $("#rain-canvas");
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)").matches;

    let w = 0, h = 0;
    const orbs = [];
    const drops = [];

    function seed() {
      w = canvas.width = window.innerWidth;
      h = canvas.height = window.innerHeight;
      orbs.length = 0;
      drops.length = 0;

      // Blurred nocturnal city bokeh lights (cool slate blue, soft ice white, warm amber streetlamps)
      const palette = [
        [116, 152, 224],
        [232, 162, 92],
        [244, 212, 168],
        [164, 186, 228],
        [214, 134, 88],
        [235, 240, 255]
      ];
      for (let i = 0; i < 24; i++) {
        const col = palette[i % palette.length];
        orbs.push({
          x: Math.random() * w,
          y: Math.random() * h,
          r: 36 + Math.random() * 115,
          vx: (Math.random() - 0.5) * 0.14,
          vy: (Math.random() - 0.5) * 0.12,
          a: 0.08 + Math.random() * 0.15,
          col
        });
      }

      // Subtle glass water droplets with top specular catchlights
      const dropCount = Math.min(85, Math.floor((w * h) / 18000));
      for (let i = 0; i < dropCount; i++) {
        drops.push({
          x: Math.random() * w,
          y: Math.random() * h,
          r: 1.6 + Math.random() * 4.4,
          vy: 0.05 + Math.random() * 0.18,
          a: 0.14 + Math.random() * 0.28
        });
      }
    }

    function drawFrame() {
      ctx.clearRect(0, 0, w, h);
      const isLight = theme === "light";

      for (const o of orbs) {
        if (!reduced) {
          o.x += o.vx;
          o.y += o.vy;
          if (o.x < -o.r) o.x = w + o.r;
          if (o.x > w + o.r) o.x = -o.r;
          if (o.y < -o.r) o.y = h + o.r;
          if (o.y > h + o.r) o.y = -o.r;
        }
        const g = ctx.createRadialGradient(o.x, o.y, 0, o.x, o.y, o.r);
        const alpha = isLight ? o.a * 0.85 : o.a;
        g.addColorStop(0, `rgba(${o.col[0]},${o.col[1]},${o.col[2]},${alpha.toFixed(3)})`);
        g.addColorStop(0.6, `rgba(${o.col[0]},${o.col[1]},${o.col[2]},${(alpha * 0.35).toFixed(3)})`);
        g.addColorStop(1, "rgba(0,0,0,0)");
        ctx.fillStyle = g;
        ctx.beginPath();
        ctx.arc(o.x, o.y, o.r, 0, Math.PI * 2);
        ctx.fill();
      }

      for (const d of drops) {
        if (!reduced) {
          d.y += d.vy;
          if (d.y > h + d.r * 2) {
            d.y = -d.r * 2;
            d.x = Math.random() * w;
          }
        }
        // Subtle refractive body
        ctx.fillStyle = isLight
          ? `rgba(255,255,255,${(d.a * 1.1).toFixed(3)})`
          : `rgba(218,228,248,${(d.a * 0.45).toFixed(3)})`;
        ctx.beginPath();
        ctx.ellipse(d.x, d.y, d.r * 0.88, d.r * 1.12, 0, 0, Math.PI * 2);
        ctx.fill();

        // Crisp droplet specular glint
        ctx.fillStyle = `rgba(255,255,255,${(d.a * 0.95).toFixed(3)})`;
        ctx.beginPath();
        ctx.arc(d.x - d.r * 0.25, d.y - d.r * 0.32, Math.max(0.7, d.r * 0.28), 0, Math.PI * 2);
        ctx.fill();
      }

      if (!reduced) requestAnimationFrame(drawFrame);
    }

    seed();
    drawFrame();
    window.addEventListener("resize", () => {
      seed();
      if (reduced) drawFrame();
    });
  }

  /* ---- Interactive Specular Glass Glare ---- */
  function initGlassGlare() {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    $$(".glass").forEach(card => {
      card.addEventListener("pointermove", e => {
        const rect = card.getBoundingClientRect();
        card.style.setProperty("--mx", `${(e.clientX - rect.left).toFixed(1)}px`);
        card.style.setProperty("--my", `${(e.clientY - rect.top).toFixed(1)}px`);
      });
    });
  }

  /* ---- Theme & Accent ---- */
  function applyTheme(t) {
    theme = t;
    document.documentElement.dataset.theme = t;
    localStorage.setItem("maw_glass_theme", t);
    $("#icon-sun").style.display = t === "dark" ? "block" : "none";
    $("#icon-moon").style.display = t === "light" ? "block" : "none";
  }

  function applyAccent(a) {
    accent = a;
    document.documentElement.dataset.accent = a;
    localStorage.setItem("maw_glass_accent", a);
    $$(".accent-dot").forEach(dot => {
      dot.setAttribute("aria-pressed", String(dot.dataset.accent === a));
    });
  }

  /* ---- Typewriter ---- */
  function runTypewriter(text) {
    const el = $("#hero-typewriter");
    if (!el) return;
    if (typewriterTimer) clearInterval(typewriterTimer);
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
      el.textContent = text;
      return;
    }
    el.textContent = "";
    let i = 0;
    typewriterTimer = setInterval(() => {
      i++;
      el.textContent = text.slice(0, i);
      if (i >= text.length) {
        clearInterval(typewriterTimer);
        typewriterTimer = null;
      }
    }, 32);
  }

  /* ---- Mode Showcase & Lightbox ---- */
  function renderMode(idx) {
    activeMode = idx;
    const m = I18N[lang].modes[idx];
    const img = $("#stage-img");
    if (img.getAttribute("src") !== m.img) {
      img.style.opacity = "0.25";
      setTimeout(() => {
        img.src = m.img;
        img.alt = m.name;
        img.style.opacity = "1";
      }, 110);
    }
    $("#stage-title").textContent = m.name;
    $("#stage-desc").textContent = m.desc;

    $$("#styles .mode-tab").forEach((b, i) => b.setAttribute("aria-selected", String(i === idx)));
    $$(".thumb-btn").forEach((b, i) => b.setAttribute("aria-selected", String(i === idx)));
    if ($("#lightbox").classList.contains("open")) {
      $("#lb-img").src = m.img;
      $("#lb-title").textContent = m.name;
    }
  }

  function openLightbox() {
    const m = I18N[lang].modes[activeMode];
    $("#lb-img").src = m.img;
    $("#lb-title").textContent = m.name;
    $("#lightbox").classList.add("open");
    document.body.style.overflow = "hidden";
  }

  function closeLightbox() {
    $("#lightbox").classList.remove("open");
    document.body.style.overflow = "";
  }

  /* ---- Language ---- */
  function applyLang(l) {
    lang = l;
    localStorage.setItem("maw_lang", l);
    document.documentElement.lang = l;
    const dict = I18N[l];

    $("#lang-label").textContent = l === "ru" ? "EN" : "RU";

    $$("[data-i18n]").forEach(el => {
      const k = el.dataset.i18n;
      if (dict[k] !== undefined) el.textContent = dict[k];
    });

    for (let n = 1; n <= 6; n++) {
      const ul = $(`#feat-list-${n}`);
      if (ul && dict[`f${n}_items`]) {
        ul.innerHTML = dict[`f${n}_items`].map(item => `<li>${item}</li>`).join("");
      }
    }

    const faqContainer = $("#faq-list");
    if (faqContainer) {
      const openIdx = $$(".faq-item").findIndex(el => el.classList.contains("open"));
      faqContainer.innerHTML = dict.faq.map((item, idx) => `
        <div class="faq-item ${idx === (openIdx >= 0 ? openIdx : 0) ? "open" : ""}">
          <button class="faq-trigger" type="button" aria-expanded="${idx === (openIdx >= 0 ? openIdx : 0)}">
            <span>${item.q}</span>
            <span class="faq-chevron" aria-hidden="true">
              <svg viewBox="0 -960 960 960"><path d="M480-344 240-584l56-56 184 184 184-184 56 56-240 240Z"/></svg>
            </span>
          </button>
          <div class="faq-body"><div class="faq-body-inner"><p>${item.a}</p></div></div>
        </div>
      `).join("");

      $$(".faq-trigger", faqContainer).forEach(btn => {
        btn.addEventListener("click", () => {
          const item = btn.closest(".faq-item");
          const willOpen = !item.classList.contains("open");
          $$(".faq-item", faqContainer).forEach(other => {
            other.classList.remove("open");
            $(".faq-trigger", other).setAttribute("aria-expanded", "false");
          });
          if (willOpen) {
            item.classList.add("open");
            btn.setAttribute("aria-expanded", "true");
          }
        });
      });
    }

    renderMode(activeMode);
    runTypewriter(dict.hero_tagline);
  }

  /* ---- Interactive install.sh flag builder ---- */
  function updateUnixCommand() {
    const base = "curl -fsSL https://raw.githubusercontent.com/mawwki/MawGram/main/install.sh | sh";
    const flags = $$(".flag-chip[aria-pressed='true']").map(b => b.dataset.flag);
    $("#unix-cmd").textContent = flags.length ? `${base} -s -- ${flags.join(" ")}` : base;
  }

  function wireCopy(btnSel, codeSel) {
    const btn = $(btnSel);
    if (!btn) return;
    btn.addEventListener("click", async () => {
      const text = $(codeSel).textContent.trim();
      try {
        await navigator.clipboard.writeText(text);
      } catch {
        const ta = document.createElement("textarea");
        ta.value = text;
        document.body.appendChild(ta);
        ta.select();
        document.execCommand("copy");
        ta.remove();
      }
      const lbl = $("span", btn);
      lbl.textContent = I18N[lang].copied;
      setTimeout(() => { lbl.textContent = I18N[lang].copy; }, 1600);
    });
  }

  /* ---- Live GitHub API Hydration ---- */
  async function hydrateGitHub() {
    try {
      const [repoRes, relRes] = await Promise.all([
        fetch("https://api.github.com/repos/mawwki/MawGram"),
        fetch("https://api.github.com/repos/mawwki/MawGram/releases")
      ]);
      if (repoRes.ok) {
        const repo = await repoRes.json();
        if (typeof repo.stargazers_count === "number") {
          const el = $("#stat-stars");
          el.textContent = String(repo.stargazers_count);
          el.hidden = false;
        }
      }
      if (relRes.ok) {
        const releases = await relRes.json();
        if (Array.isArray(releases) && releases.length > 0) {
          const latest = releases[0];
          if (latest.tag_name) {
            $("#hero-version").textContent = latest.tag_name;
            $("#hero-version-wrap").hidden = false;
          }
          let totalDl = 0;
          releases.forEach(r => (r.assets || []).forEach(a => { totalDl += a.download_count || 0; }));
          if (totalDl > 0) {
            const dlEl = $("#stat-downloads");
            dlEl.textContent = totalDl >= 1000 ? `${(totalDl / 1000).toFixed(1)}k` : String(totalDl);
            dlEl.hidden = false;
          }
          const setup = (latest.assets || []).find(a => /setup.*\.exe$/i.test(a.name));
          const portable = (latest.assets || []).find(a => /portable.*\.zip$/i.test(a.name));
          if (setup) {
            $("#dl-win-setup").href = setup.browser_download_url;
            $("#hero-dl-win").href = setup.browser_download_url;
          }
          if (portable) {
            $("#dl-win-portable").href = portable.browser_download_url;
          }
        }
      }
    } catch {
      /* Offline or rate-limited — default static links work cleanly */
    }
  }

  /* ---- Scroll Reveal ---- */
  function initReveal() {
    const els = $$(".reveal");
    if (!("IntersectionObserver" in window)) {
      els.forEach(e => e.classList.add("is-visible"));
      return;
    }
    const io = new IntersectionObserver((entries) => {
      entries.forEach(ent => {
        if (ent.isIntersecting) {
          ent.target.classList.add("is-visible");
          io.unobserve(ent.target);
        }
      });
    }, { threshold: 0.08 });
    els.forEach(e => io.observe(e));
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyTheme(theme);
    applyAccent(accent);
    applyLang(lang);
    initRainBokeh();
    initGlassGlare();
    initReveal();
    hydrateGitHub();

    $("#theme-toggle").addEventListener("click", () => applyTheme(theme === "dark" ? "light" : "dark"));
    $("#lang-toggle").addEventListener("click", () => applyLang(lang === "ru" ? "en" : "ru"));
    $$(".accent-dot").forEach(dot => dot.addEventListener("click", () => applyAccent(dot.dataset.accent)));

    $$("#styles .mode-tab").forEach((btn, idx) => btn.addEventListener("click", () => renderMode(idx)));
    $$(".thumb-btn").forEach((btn, idx) => btn.addEventListener("click", () => renderMode(idx)));

    $("#stage-frame").addEventListener("click", openLightbox);
    $("#lb-close").addEventListener("click", closeLightbox);
    $("#lb-prev").addEventListener("click", () => renderMode((activeMode + 3) % 4));
    $("#lb-next").addEventListener("click", () => renderMode((activeMode + 1) % 4));
    $("#lightbox").addEventListener("click", e => { if (e.target.id === "lightbox") closeLightbox(); });
    document.addEventListener("keydown", e => {
      if (!$("#lightbox").classList.contains("open")) return;
      if (e.key === "Escape") closeLightbox();
      if (e.key === "ArrowLeft") renderMode((activeMode + 3) % 4);
      if (e.key === "ArrowRight") renderMode((activeMode + 1) % 4);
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
        const active = chip.getAttribute("aria-pressed") === "true";
        chip.setAttribute("aria-pressed", String(!active));
        updateUnixCommand();
      });
    });
    updateUnixCommand();

    wireCopy("#copy-unix", "#unix-cmd");
    wireCopy("#copy-gentoo", "#gentoo-cmd");
  });
})();
