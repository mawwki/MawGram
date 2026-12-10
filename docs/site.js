/* ==========================================================================
   MawGram — exteragram.app/ru Inspired Interactive & Scroll-Alive Script
   ========================================================================== */

(() => {
  const I18N = {
    ru: {
      nav_credits: "Команда и код",
      nav_features: "Функции",
      nav_download: "Скачать",
      hero_sub: "Модифицированный клиент Telegram для ПК на основе exDesktop с Liquid Glass и Material 3 Expressive.",
      hero_fork: "Форк exDesktop · GPL-3.0",
      stage_title: "Функции",
      stage_sub: "Посмотрите на 4 режима интерфейса и возможности, которые делают MawGram особенным!",
      modes: [
        {
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Полупрозрачное стекло поверх живого фона, плавающие пузыри сообщений и мягкий блюр."
        },
        {
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: тональные поверхности без рамок, живые фигуры и 10-лепестковая навигация."
        },
        {
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Чистый скруглённый Material 3 из беты 0.5 с нейтральной спокойной палитрой."
        },
        {
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Классический интерфейс Telegram Desktop со всеми инструментами MawGram и плагинами."
        }
      ],
      f1_note: "*4 режима стиля на выбор",
      f1_title: "Динамическая тема и Glass",
      f1_desc: "Испытайте MawGram с лучшей реализацией Liquid Glass и Material 3 Expressive: выберите любой акцентный цвет, и вся тональная палитра перестроится мгновенно.",
      v1_in: "Доброе утро! Попробуй сменить цвет ↑",
      v1_out: "Палитра обновилась на лету ✨",
      f2_title: "Обновлённый интерфейс",
      f2_desc: "Настраивайте всё под себя: Smooth Scrolling, глобальные пружинные анимации, 7 иконок приложения, нижняя панель быстрых чатов и «Кот-почтальон».",
      v2_r1: "Liquid Glass и блюр",
      v2_r1_sub: "Прозрачные панели и пузыри",
      v2_r2: "Smooth Scrolling",
      v2_r2_sub: "Плавная прокрутка 120 Гц",
      v2_r3: "Панель быстрых чатов",
      v2_r3_sub: "Мгновенный переход снизу окна",
      v2_r4: "«Кот-почтальон» и коты",
      v2_r4_sub: "Вкладка «Смешнявки»",
      f3_title: "Плагины и PluginGuard",
      f3_desc: "Совместимый движок плагинов форматов .plugin, .elyx и .eaf. Локальная векторная модель PluginGuard проверяет каждый плагин до установки, а песочница защищает ваши данные.",
      v3_safe: "Безопасно ✓",
      f4_title: "Приватность и AyuGram",
      f4_desc: "Режим призрака, сохранение удалённых сообщений и истории правок, Streamer Mode, снятие лимита аккаунтов и предупреждение при вставке паролей и API-ключей.",
      v4_1: "Режим призрака",
      v4_1_b: "AyuGram",
      v4_2: "Удалённые и история правок",
      v4_2_b: "Локально",
      v4_3: "Streamer Mode и защита ключей",
      v4_3_b: "Активно",
      f5_title: "Увеличение скорости и прокси",
      f5_desc: "Ускорьте загрузку и отправку медиа, используйте встроенный tg-ws-proxy и получайте автоматические обновления с проверкой SHA-256 без потери чатов.",
      v5_label: "Увеличение скорости загрузки",
      v5_s0: "Откл.",
      v5_s1: "Быстро",
      v5_s2: "Ультра",
      v5_proxy: "Встроенный tg-ws-proxy",
      more_title: "И ещё многое другое",
      more_sub: "Мы постоянно работаем над улучшением MawGram — автообновления приходят прямо в клиент.",
      more_btn: "Скачать",
      team_title: "Команда и исходный код",
      t1_role: "Автор и разработчик MawGram",
      t2_role: "Материнский проект (исходный код)",
      t2_lic: "GPL-3.0 · Основа",
      t3_role: "Базовый клиент (основа exDesktop)",
      t4_role: "Функции и формат плагинов",
      t5_role: "Режим призрака и примеры для ПК",
      t6_role: "Встроенный WebSocket-прокси и защита",
      dl_title: "Скачайте",
      dl_win_s_sub: "Установщик Windows",
      dl_win_s_name: "Setup x64",
      dl_win_p_sub: "Портативная версия",
      dl_win_p_name: "Portable ZIP",
      dl_unix_sub: "Linux и macOS",
      dl_unix_name: "install.sh",
      dl_tg_sub: "Откройте в",
      dl_tg_name: "Telegram",
      copy: "Копировать",
      copied: "Скопировано!",
      dl_caption: "Все сборки проверяются по SHA-256 и при обновлении сохраняют tdata/, extera_config.json и plugins/.",
      foot_note: "MawGram · GNU General Public License v3.0 · форк exDesktop",
      foot_channel: "Канал",
      foot_chat: "Чат",
      foot_issues: "Баги (Issues)",
      lb_close: "Закрыть"
    },
    en: {
      nav_credits: "Credits",
      nav_features: "Features",
      nav_download: "Download",
      hero_sub: "A modified Telegram desktop client based on exDesktop featuring Liquid Glass and Material 3 Expressive.",
      hero_fork: "Fork of exDesktop · GPL-3.0",
      stage_title: "Features",
      stage_sub: "Explore 4 interface styles and the features that make MawGram truly special!",
      modes: [
        {
          name: "Glass + MD3E",
          img: "screenshots/glass-md3e.jpg",
          desc: "Translucent glass over an atmospheric wallpaper, floating bubbles and soft frosted blur."
        },
        {
          name: "MD3E",
          img: "screenshots/md3e.jpg",
          desc: "Material Design 3 Expressive: borderless tonal elevation, live background shapes and a 10-petal nav pill."
        },
        {
          name: "baseMD3",
          img: "screenshots/base-md3.jpg",
          desc: "Clean rounded Material 3 style from beta 0.5 with calm neutral surfaces."
        },
        {
          name: "Telegram",
          img: "screenshots/telegram.jpg",
          desc: "Classic Telegram Desktop interface enhanced with all MawGram tools and plugins."
        }
      ],
      f1_note: "*4 UI styles included",
      f1_title: "Dynamic theme & Glass",
      f1_desc: "Experience MawGram with Liquid Glass and Material 3 Expressive: pick any accent color and the entire tonal palette adapts immediately.",
      v1_in: "Good morning! Try picking a color ↑",
      v1_out: "Tonal palette updated live ✨",
      f2_title: "Refined interface",
      f2_desc: "Customize everything to your taste: Smooth Scrolling, global spring animations, 7 app icons, bottom quick chats bar and «Cat messenger».",
      v2_r1: "Liquid Glass & blur",
      v2_r1_sub: "Translucent panels and bubbles",
      v2_r2: "Smooth Scrolling",
      v2_r2_sub: "Silky 120Hz scrolling",
      v2_r3: "Quick chats bar",
      v2_r3_sub: "Instant chat switcher dock",
      v2_r4: "«Cat messenger» & cats",
      v2_r4_sub: "Fun stuff section",
      f3_title: "Plugins & PluginGuard",
      f3_desc: "Compatible plugin engine for .plugin, .elyx and .eaf formats. The local PluginGuard vector model scans every plugin before install while sandboxing keeps you safe.",
      v3_safe: "Verified ✓",
      f4_title: "Privacy & AyuGram",
      f4_desc: "Ghost mode, saved deleted messages and edit history, Streamer Mode, unlimited accounts and warnings when pasting passwords or API keys.",
      v4_1: "Ghost mode",
      v4_1_b: "AyuGram",
      v4_2: "Deleted & edit history",
      v4_2_b: "Local",
      v4_3: "Streamer Mode & secret guard",
      v4_3_b: "Active",
      f5_title: "Download boost & proxy",
      f5_desc: "Boost media download and upload speeds, connect through built-in tg-ws-proxy and receive automatic SHA-256 verified updates without losing data.",
      v5_label: "Download speed boost",
      v5_s0: "Off",
      v5_s1: "Fast",
      v5_s2: "Ultra",
      v5_proxy: "Built-in tg-ws-proxy",
      more_title: "And much more",
      more_sub: "We're constantly improving MawGram — automatic updates arrive straight in the app.",
      more_btn: "Download",
      team_title: "Team & source code",
      t1_role: "MawGram Author & Developer",
      t2_role: "Parent project (client sources)",
      t2_lic: "GPL-3.0 · Parent",
      t3_role: "Upstream base client",
      t4_role: "Features and plugin format",
      t5_role: "Ghost mode & desktop references",
      t6_role: "Built-in WebSocket proxy & security",
      dl_title: "Download",
      dl_win_s_sub: "Windows Installer",
      dl_win_s_name: "Setup x64",
      dl_win_p_sub: "Portable Build",
      dl_win_p_name: "Portable ZIP",
      dl_unix_sub: "Linux & macOS",
      dl_unix_name: "install.sh",
      dl_tg_sub: "Open in",
      dl_tg_name: "Telegram",
      copy: "Copy",
      copied: "Copied!",
      dl_caption: "All builds are verified via SHA-256 and preserve tdata/, extera_config.json and plugins/ on update.",
      foot_note: "MawGram · GNU General Public License v3.0 · fork of exDesktop",
      foot_channel: "Channel",
      foot_chat: "Chat",
      foot_issues: "Issues",
      lb_close: "Close"
    }
  };

  let lang = localStorage.getItem("maw_lang") || ((navigator.language || "ru").toLowerCase().startsWith("ru") ? "ru" : "en");
  let activeSlide = 0;
  let slideTimer = null;

  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const reduced = () => window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* ---- Protruding Style Card Carousel ---- */
  function setSlide(idx) {
    activeSlide = idx;
    const m = I18N[lang].modes[idx];
    $$(".protruding-slide").forEach((el, i) => el.classList.toggle("active", i === idx));
    $$(".protruding-tab").forEach((el, i) => el.setAttribute("aria-selected", String(i === idx)));
    $$(".p-dot").forEach((el, i) => el.setAttribute("aria-selected", String(i === idx)));
    $("#protruding-desc").textContent = m.desc;
  }

  function resetSlideTimer() {
    if (slideTimer) clearInterval(slideTimer);
    if (reduced()) return;
    slideTimer = setInterval(() => setSlide((activeSlide + 1) % 4), 4800);
  }

  /* ---- Living Scroll Choreography (parallax float icons + rising mockup) ---- */
  function initScrollMotion() {
    const topbar = $("#topbar");
    const mockup = $("#desktop-frame");
    const floats = $$(".float-item");
    const speeds = [0.16, -0.22, 0.28, -0.14, 0.22, -0.18, 0.20];

    let rafId = null;
    function update() {
      rafId = null;
      const y = window.scrollY;
      topbar.classList.toggle("scrolled", y > 16);

      if (reduced()) return;

      // Floating hero icons gently parallax on scroll
      floats.forEach((el, i) => {
        const shift = y * speeds[i % speeds.length];
        el.style.transform = `translate3d(0, ${shift.toFixed(1)}px, 0) rotate(${(shift * 0.08).toFixed(1)}deg)`;
      });

      // Desktop mockup lifts upright smoothly from 3D tilt as you scroll in
      if (mockup) {
        const p = clamp(y / 380, 0, 1);
        mockup.style.setProperty("--mock-rx", `${((1 - p) * 6).toFixed(2)}deg`);
        mockup.style.setProperty("--mock-s", (0.96 + p * 0.04).toFixed(4));
        mockup.style.setProperty("--mock-y", `${(-p * 14).toFixed(1)}px`);
      }
    }

    window.addEventListener("scroll", () => {
      if (!rafId) rafId = requestAnimationFrame(update);
    }, { passive: true });
    update();
  }

  /* ---- Language ---- */
  function applyLang(l) {
    lang = l;
    localStorage.setItem("maw_lang", l);
    document.documentElement.lang = l;
    const d = I18N[l];

    $$(".lang-btn").forEach(b => b.setAttribute("aria-pressed", String(b.dataset.lang === l)));

    $$("[data-i18n]").forEach(el => {
      const k = el.dataset.i18n;
      if (d[k] !== undefined) el.textContent = d[k];
    });

    // Update marquee download button repeating text
    $$(".marquee-cta-track span").forEach(sp => { sp.textContent = d.nav_download; });

    setSlide(activeSlide);
  }

  /* ---- Lightbox ---- */
  function openLightbox(idx) {
    const dlg = $("#lightbox");
    const m = I18N[lang].modes[idx];
    dlg.dataset.idx = String(idx);
    $("#lb-img").src = m.img;
    $("#lb-title").textContent = m.name;
    if (!dlg.open) dlg.showModal();
  }

  /* ---- Live GitHub Release Hydration ---- */
  async function hydrateGitHub() {
    try {
      const res = await fetch("https://api.github.com/repos/mawwki/MawGram/releases");
      if (!res.ok) return;
      const releases = await res.json();
      if (!Array.isArray(releases) || !releases.length) return;
      const latest = releases[0];
      if (latest.tag_name) $("#hero-version").textContent = latest.tag_name;
      const setup = (latest.assets || []).find(a => /setup.*\.exe$/i.test(a.name));
      const portable = (latest.assets || []).find(a => /portable.*\.zip$/i.test(a.name));
      if (setup) {
        $("#dl-setup").href = setup.browser_download_url;
        if (setup.size) $("#dl-setup-sub").textContent = `Windows · ${(setup.size / 1048576).toFixed(0)} MB`;
      }
      if (portable) {
        $("#dl-portable").href = portable.browser_download_url;
        if (portable.size) $("#dl-portable-sub").textContent = `Portable · ${(portable.size / 1048576).toFixed(0)} MB`;
      }
    } catch {}
  }

  /* ---- Reveal Observer ---- */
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
    }, { threshold: 0.14 });
    els.forEach(e => io.observe(e));
  }

  document.addEventListener("DOMContentLoaded", () => {
    applyLang(lang);
    initScrollMotion();
    initReveal();
    resetSlideTimer();
    hydrateGitHub();

    $$(".lang-btn").forEach(b => b.addEventListener("click", () => applyLang(b.dataset.lang)));

    $$(".protruding-tab").forEach((b, i) => b.addEventListener("click", () => {
      setSlide(i);
      resetSlideTimer();
    }));
    $$(".p-dot").forEach((b, i) => b.addEventListener("click", () => {
      setSlide(i);
      resetSlideTimer();
    }));

    // Lightbox triggers
    $("#desktop-screen").addEventListener("click", () => openLightbox(0));
    $("#protruding-viewport").addEventListener("click", () => openLightbox(activeSlide));
    const dlg = $("#lightbox");
    $("#lb-close").addEventListener("click", () => dlg.close());
    $("#lb-prev").addEventListener("click", () => openLightbox((Number(dlg.dataset.idx || 0) + 3) % 4));
    $("#lb-next").addEventListener("click", () => openLightbox((Number(dlg.dataset.idx || 0) + 1) % 4));
    dlg.addEventListener("click", e => { if (e.target === dlg) dlg.close(); });

    // Visual 1: Interactive color swatches
    $$(".v1-swatch").forEach(btn => {
      btn.addEventListener("click", () => {
        $$(".v1-swatch").forEach(s => s.setAttribute("aria-pressed", String(s === btn)));
        document.documentElement.style.setProperty("--dyn-accent", btn.dataset.color);
      });
    });

    // Visual 2: Interactive MD3E toggles
    $$(".md3-switch").forEach(sw => {
      sw.addEventListener("click", () => {
        sw.setAttribute("aria-checked", String(sw.getAttribute("aria-checked") !== "true"));
      });
    });

    // Visual 5: Interactive speed boost slider
    const slider = $("#speed-slider");
    const stops = $$(".v5-stops span");
    if (slider) {
      slider.addEventListener("input", () => {
        const v = Number(slider.value);
        stops.forEach((s, i) => s.classList.toggle("active", i === v));
      });
    }

    // Copy install.sh button + scroll to unix box
    const copyBtn = $("#copy-unix");
    async function copyUnix() {
      const cmd = $("#unix-cmd").textContent.trim();
      try { await navigator.clipboard.writeText(cmd); } catch {}
      copyBtn.textContent = I18N[lang].copied;
      setTimeout(() => { copyBtn.textContent = I18N[lang].copy; }, 1600);
    }
    copyBtn.addEventListener("click", copyUnix);
    $("#dl-unix-pill").addEventListener("click", e => {
      e.preventDefault();
      copyUnix();
      $("#unix-box").scrollIntoView({ behavior: "smooth", block: "center" });
    });
  });
})();
