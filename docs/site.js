/* ==========================================================================
   MawGram Product Site — Smoked Liquid Glass Interactive Controller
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
      zoom_hint: "Во весь экран",
      modes: [
        {
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Полупрозрачное дымчатое стекло, размытый фон, парящие пузыри сообщений и мягкие блики."
        },
        {
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: разделение слоёв только тональными поверхностями, живые фигуры на фоне и 10-лепестковая навигация."
        },
        {
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Спокойный скруглённый Material 3 стиль из беты 0.5 с нейтральной графитовой палитрой."
        },
        {
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Привычный классический Telegram Desktop со всеми инструментами MawGram, AyuGram и плагинами."
        }
      ],
      feat_kicker: "Возможности",
      feat_title: "Продумано до каждого пикселя",
      feat_sub: "Визуальная эстетика Liquid Glass в сочетании с мощью десктопного клиента.",
      b1_title: "Liquid Glass и 4 режима интерфейса",
      b1_lead: "Переключайтесь на лету между Glass + MD3E, MD3E, baseMD3 и классическим Telegram с динамической палитрой из любого акцентного цвета.",
      b1_pills: ["Smooth Scrolling", "Глобальные анимации", "7 иконок приложения", "Окно звонка Glass", "Splash screen"],
      b2_title: "Плагины и защита PluginGuard",
      b2_lead: "Локальная векторная модель проверяет каждый плагин до установки, а песочница ограничивает права доступа.",
      b2_pills: [".plugin / .elyx / .eaf", "Песочница", "ИИ-портирование", "AI Chat [бета]"],
      b3_title: "Приватность и AyuGram",
      b3_lead: "Режим призрака, сохранение удалённых сообщений и истории правок, Streamer Mode и предупреждение при вставке паролей.",
      b3_pills: ["Без лимита аккаунтов", "Скрытие номера", "ID и дата рег."],
      b4_title: "Сообщения и быстрый доступ",
      b4_lead: "Нижняя панель быстрых чатов, QuoteReply, перевод с сохранением форматирования и пересылка с других аккаунтов.",
      b4_pills: ["Панель быстрых чатов", "QuoteReply", "Макс. отложка"],
      b5_title: "Сеть, медиа и «Смешнявки»",
      b5_lead: "Встроенный tg-ws-proxy, ускорение загрузок, кружки из видео, MD3E-уведомления, бегающие коты и «Кот-почтальон».",
      b5_pills: ["tg-ws-proxy", "Локальный Premium", "SHA-256 обновления"],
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
      zoom_hint: "Fullscreen",
      modes: [
        {
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Smoked translucent glass panels, blurred atmospheric wallpaper, floating message bubbles and soft specular highlights."
        },
        {
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: borderless tonal surfaces, animated background shapes and a 10-petal scalloped navigation tab."
        },
        {
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Clean rounded Material 3 style from beta 0.5 with a calm neutral dark graphite palette."
        },
        {
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Classic Telegram Desktop look enhanced with all MawGram, AyuGram, Streamer Mode and plugin capabilities."
        }
      ],
      feat_kicker: "Features",
      feat_title: "Crafted down to every pixel",
      feat_sub: "Tactile Liquid Glass aesthetics paired with the full power of a desktop client.",
      b1_title: "Liquid Glass & 4 UI modes",
      b1_lead: "Switch seamlessly between Glass + MD3E, MD3E, baseMD3 and classic Telegram with a dynamic tonal palette from any accent color.",
      b1_pills: ["Smooth Scrolling", "Global animations", "7 app icons", "Glass call window", "Splash screen"],
      b2_title: "Plugins & PluginGuard security",
      b2_lead: "A local vector model scans every plugin before installation while sandboxing keeps permissions under your control.",
      b2_pills: [".plugin / .elyx / .eaf", "Sandbox", "AI porting", "AI Chat [beta]"],
      b3_title: "Privacy & AyuGram",
      b3_lead: "Ghost mode, saved deleted messages and edit history, Streamer Mode, and warnings when pasting passwords or API keys.",
      b3_pills: ["Unlimited accounts", "Hide phone", "IDs & reg dates"],
      b4_title: "Messages & quick access",
      b4_lead: "Bottom quick chats bar, built-in QuoteReply, formatting-preserving translation and cross-account forwarding.",
      b4_pills: ["Quick chats bar", "QuoteReply", "Max schedule"],
      b5_title: "Network, media & «Fun stuff»",
      b5_lead: "Built-in tg-ws-proxy, faster downloads, video circles from files, MD3E alerts, running cats and «Cat messenger».",
      b5_pills: ["tg-ws-proxy", "Local Premium", "SHA-256 updates"],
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

  let lang = localStorage.getItem("maw_lang") || ((navigator.language || "ru").toLowerCase().startsWith("ru") ? "ru" : "en");
  let theme = localStorage.getItem("maw_v3_theme") || "dark";
  let activeMode = 0;

  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];

  function applyTheme(t) {
    theme = t;
    document.documentElement.dataset.theme = t;
    localStorage.setItem("maw_v3_theme", t);
    $("#icon-sun").style.display = t === "dark" ? "block" : "none";
    $("#icon-moon").style.display = t === "light" ? "block" : "none";
  }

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
      }, 100);
    }
    $("#mode-caption").textContent = m.desc;
    $$(".mode-btn").forEach((b, i) => b.setAttribute("aria-selected", String(i === idx)));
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

    for (let n = 1; n <= 5; n++) {
      const box = $(`#b${n}-pills`);
      if (box && d[`b${n}_pills`]) {
        box.innerHTML = d[`b${n}_pills`].map(t => `<span>${t}</span>`).join("");
      }
    }

    const faqEl = $("#faq-sheet");
    if (faqEl) {
      const openIdx = $$(".faq-item").findIndex(el => el.classList.contains("open"));
      const activeFaq = openIdx >= 0 ? openIdx : 0;
      faqEl.innerHTML = d.faq.map((item, idx) => `
        <div class="faq-item ${idx === activeFaq ? "open" : ""}">
          <button class="faq-trigger" type="button" aria-expanded="${idx === activeFaq}">
            <span>${item.q}</span>
            <span class="faq-plus" aria-hidden="true">
              <svg viewBox="0 -960 960 960"><path d="M440-440H200v-80h240v-240h80v240h240v80H520v240h-80v-240Z"/></svg>
            </span>
          </button>
          <div class="faq-body"><div class="faq-body-inner"><p>${item.a}</p></div></div>
        </div>
      `).join("");

      $$(".faq-trigger", faqEl).forEach(btn => {
        btn.addEventListener("click", () => {
          const item = btn.closest(".faq-item");
          const willOpen = !item.classList.contains("open");
          $$(".faq-item", faqEl).forEach(o => {
            o.classList.remove("open");
            $(".faq-trigger", o).setAttribute("aria-expanded", "false");
          });
          if (willOpen) {
            item.classList.add("open");
            btn.setAttribute("aria-expanded", "true");
          }
        });
      });
    }

    renderMode(activeMode);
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
          $("#meta-stars").textContent = `★ ${repo.stargazers_count}`;
        }
      }
      if (relRes.ok) {
        const releases = await relRes.json();
        if (Array.isArray(releases) && releases.length > 0) {
          const latest = releases[0];
          if (latest.tag_name) $("#badge-version").textContent = latest.tag_name;
          let dl = 0;
          releases.forEach(r => (r.assets || []).forEach(a => { dl += a.download_count || 0; }));
          if (dl > 0) $("#meta-downloads").textContent = `${dl} ↓`;
          const setup = (latest.assets || []).find(a => /setup.*\.exe$/i.test(a.name));
          const portable = (latest.assets || []).find(a => /portable.*\.zip$/i.test(a.name));
          if (setup) {
            $("#hero-dl-win").href = setup.browser_download_url;
            $("#dl-win-setup").href = setup.browser_download_url;
          }
          if (portable) $("#dl-win-portable").href = portable.browser_download_url;
        }
      }
    } catch {}
  }

  function initSpotlight() {
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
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
          io.unobserve(ent.target);
        }
      });
    }, { threshold: 0.08 });
    els.forEach(e => io.observe(e));
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyTheme(theme);
    applyLang(lang);
    initSpotlight();
    initReveal();
    hydrateGitHub();

    $("#theme-toggle").addEventListener("click", () => applyTheme(theme === "dark" ? "light" : "dark"));
    $("#lang-toggle").addEventListener("click", () => applyLang(lang === "ru" ? "en" : "ru"));

    $$(".mode-btn").forEach((b, i) => b.addEventListener("click", () => renderMode(i)));
    $("#window-viewport").addEventListener("click", openLightbox);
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
        chip.setAttribute("aria-pressed", String(chip.getAttribute("aria-pressed") !== "true"));
        updateUnixCmd();
      });
    });
    updateUnixCmd();

    wireCopy("#copy-unix", "#unix-cmd");
    wireCopy("#copy-gentoo", "#gentoo-cmd");
  });
})();
