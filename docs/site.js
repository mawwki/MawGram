(() => {
  "use strict";

  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => Array.from(r.querySelectorAll(s));
  const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
  const reduced = () => window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* --------------------------------------------------------------------------
     1. Exact JS port of style::ComputeMd3Palette (style_core.cpp)
     Computes MawGram's authentic calm tonal MD3E dark surfaces from any seed!
     -------------------------------------------------------------------------- */
  function hexToHsl(hex) {
    const clean = hex.replace("#", "");
    const r = parseInt(clean.slice(0, 2), 16) / 255;
    const g = parseInt(clean.slice(2, 4), 16) / 255;
    const b = parseInt(clean.slice(4, 6), 16) / 255;
    const max = Math.max(r, g, b), min = Math.min(r, g, b);
    let h = 0, s = 0;
    const l = (max + min) / 2;
    if (max !== min) {
      const d = max - min;
      s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
      switch (max) {
        case r: h = (g - b) / d + (g < b ? 6 : 0); break;
        case g: h = (b - r) / d + 2; break;
        case b: h = (r - g) / d + 4; break;
      }
      h /= 6;
    }
    return [h, s, l];
  }

  function hsla(h, s, l, a = 1) {
    const hh = ((h % 1) + 1) % 1;
    const deg = (hh * 360).toFixed(1);
    const sp = (clamp(s, 0, 1) * 100).toFixed(1);
    const lp = (clamp(l, 0, 1) * 100).toFixed(1);
    return a >= 0.999 ? `hsl(${deg} ${sp}% ${lp}%)` : `hsl(${deg} ${sp}% ${lp}% / ${a})`;
  }

  function applyMd3Seed(hex) {
    const [h, s] = hexToHsl(hex);
    const primarySat = clamp(s * 1.05 + 0.06, 0.14, 0.72);
    const surfSat = clamp(s * 0.34 + 0.04, 0.06, 0.24);
    const h2 = (h + 18 / 360) % 1;
    const h3 = (h + 36 / 360) % 1;

    const root = document.documentElement.style;
    root.setProperty("--md-surface", hsla(h, surfSat, 0.095));
    root.setProperty("--md-surface-deep", hsla(h, surfSat, 0.064));
    root.setProperty("--md-surface-low", hsla(h, surfSat * 1.05, 0.125));
    root.setProperty("--md-surface-container", hsla(h, surfSat * 1.10, 0.155));
    root.setProperty("--md-surface-high", hsla(h, surfSat * 1.15, 0.195));
    root.setProperty("--md-surface-highest", hsla(h, surfSat * 1.20, 0.240));
    root.setProperty("--md-primary", hsla(h, clamp(primarySat * 1.15, 0.20, 0.78), 0.76));
    root.setProperty("--md-on-primary", hsla(h, primarySat * 0.55, 0.14));
    root.setProperty("--md-primary-container", hsla(h, clamp(s * 0.80 + 0.08, 0.14, 0.52), 0.27));
    root.setProperty("--md-on-primary-container", hsla(h, Math.min(primarySat, 0.55), 0.93));
    root.setProperty("--md-secondary-container", hsla(h2, clamp(s * 0.55 + 0.05, 0.10, 0.36), 0.22));
    root.setProperty("--md-tertiary-container", hsla(h3, clamp(s * 0.65 + 0.06, 0.12, 0.42), 0.24));

    root.setProperty("--md-glass", hsla(h, surfSat * 1.05, 0.125, 0.56));
    root.setProperty("--md-glass-strong", hsla(h, surfSat * 1.12, 0.155, 0.72));
    root.setProperty("--md-glass-card", hsla(h, surfSat * 1.12, 0.155, 0.54));
    root.setProperty("--md-glass-pill", hsla(h, surfSat * 1.15, 0.195, 0.50));
    root.setProperty("--md-glass-stage", hsla(h, surfSat, 0.064, 0.64));
    root.setProperty("--md-glow-1", hsla(h, clamp(s * 0.80 + 0.08, 0.14, 0.52), 0.29, 0.52));
    root.setProperty("--md-glow-2", hsla(h2, clamp(s * 0.55 + 0.05, 0.10, 0.36), 0.24, 0.44));
    root.setProperty("--md-shape-1", hsla(h, clamp(s * 0.80 + 0.08, 0.14, 0.52), 0.29, 0.50));
    root.setProperty("--md-shape-2", hsla(h2, clamp(s * 0.55 + 0.05, 0.10, 0.36), 0.24, 0.46));
    root.setProperty("--md-shape-3", hsla(h3, clamp(s * 0.65 + 0.06, 0.12, 0.42), 0.26, 0.40));
  }

  /* --------------------------------------------------------------------------
     2. Exact ScallopedCookiePath & OrganicBlobPath SVG Generators (maw_glass.cpp)
     -------------------------------------------------------------------------- */
  function buildPolarSvg(lobes, amp, amp2 = 0, samples = 120) {
    const cx = 100, cy = 100, baseR = 84;
    let d = "";
    for (let i = 0; i < samples; i++) {
      const a = (i / samples) * Math.PI * 2;
      const r = baseR * (1 + amp * Math.cos(lobes * a) + amp2 * Math.sin((lobes - 2) * a));
      const x = (cx + r * Math.cos(a)).toFixed(2);
      const y = (cy + r * Math.sin(a)).toFixed(2);
      d += (i === 0 ? `M${x},${y}` : `L${x},${y}`);
    }
    d += "Z";
    return `<svg viewBox="0 0 200 200" aria-hidden="true"><path d="${d}" fill="currentColor"/></svg>`;
  }

  function injectClientShapes() {
    const amoeba = $("#bg-amoeba");
    const cookie = $("#bg-cookie");
    const flower = $("#bg-flower");
    if (amoeba) amoeba.innerHTML = buildPolarSvg(5, 0.13, 0.05, 110);
    if (cookie) cookie.innerHTML = buildPolarSvg(10, 0.088, 0, 140);
    if (flower) flower.innerHTML = buildPolarSvg(8, 0.095, 0, 120);

    const heroWrap = $("#hero-cookie-wrap");
    if (heroWrap) {
      heroWrap.insertAdjacentHTML("afterbegin", buildPolarSvg(10, 0.09, 0, 120));
    }

    const cookie10Svg = buildPolarSvg(10, 0.095, 0, 100);
    $$("[data-cookie='10']").forEach(el => { el.innerHTML = cookie10Svg; });
  }

  /* --------------------------------------------------------------------------
     3. Internationalization (RU default + instant EN switch)
     -------------------------------------------------------------------------- */
  const I18N = {
    ru: {
      title: "MawGram — Telegram для ПК с Liquid Glass и Material 3 Expressive",
      navStyles: "Режимы",
      navFeatures: "Фишки",
      navCredits: "Код",
      dlShort: "Скачать",
      heroSub: "Telegram для ПК на базе exDesktop с настоящим Liquid Glass, живым Material 3 Expressive и плагинами.",
      heroCta: "Скачать для ПК",
      heroFork: "· Форк exDesktop",
      seedLabel: "Акцент MD3E",
      stageTitle: "4 режима стиля",
      stageSub: "Переключайтесь на лету между Liquid Glass, живым MD3E без 1px-рамок, строгим baseMD3 и классикой Telegram.",
      f1Tag: "Liquid Glass · Tonal MD3E",
      f1Title: "Стекло и живая тональная палитра",
      f1Body: "Движок ComputeMd3Palette строит спокойные тональные поверхности из любого акцентного цвета без кислотной перенасыщенности — как в режиме MD3E, так и поверх матового Liquid Glass.",
      gMsg1: "Слои разделяются только тоном и блюром — никаких резких 1px-рамок.",
      gMsg2: "Выбери любой акцент сверху — весь сайт пересчитает палитру как клиент ✨",
      gPlaceholder: "Наведи на кнопку отправки →",
      f2Tag: "ExdSpring · Scalloped UI",
      f2Title: "Живые контролы, которые хочется трогать",
      f2Body: "10-лепестковая «печенька» активной папки, пружинные переключатели с лёгким сжатием, волнистый трек медиа-слайдера и плавная прокрутка 120 Гц работают прямо внутри клиента.",
      t1Title: "Пружинная физика ExdSpring",
      t1Sub: "Плавная прокрутка 120 Гц и овершут",
      t2Title: "Панель быстрых чатов",
      t2Sub: "Мгновенные переходы и «Кот-почтальон»",
      waveTitle: "Волнистый медиа-ползунок",
      f3Tag: "AyuGram · Plugins · Proxy",
      f3Title: "Всё нужное уже внутри",
      f3Body: "Безлимит аккаунтов, защита от вставки паролей, безопасный движок плагинов и встроенный WebSocket-прокси — ничего не нужно доустанавливать вручную.",
      b1Title: "Приватность AyuGram",
      b1Sub: "Режим призрака, удалённые и история правок, Streamer Mode",
      b1Tag: "Локально",
      b2Title: "Плагины и PluginGuard",
      b2Sub: "Форматы .plugin, .elyx, .eaf + локальная проверка безопасности",
      b2Tag: "Песочница",
      b3Title: "tg-ws-proxy и автообновления",
      b3Sub: "Ускорение загрузки медиа и обновления с проверкой SHA-256",
      dlTitle: "Скачать MawGram",
      setupSub: "Установщик Windows",
      portableSub: "Портативная версия",
      tgSub: "Канал и апдейты",
      copy: "Копировать",
      copied: "Скопировано!",
      dlCaption: "Все релизы проверяются по SHA-256 и сохраняют tdata/, extera_config.json и plugins/.",
      creditsTitle: "Открытый исходный код и основа",
      cParent: "Материнский проект",
      cAuthor: "Автор MawGram",
      footerCopy: "MawGram · GNU General Public License v3.0 · Форк exDesktop",
      fChannel: "Канал",
      fChat: "Чат",
      fIssues: "Баги",
      slides: [
        { name: "Glass + MD3E", desc: "Матовое стекло поверх живого фона, плавающие пузыри и мягкий блюр.", src: "screenshots/glass-md3e.jpg" },
        { name: "MD3E", desc: "Спокойные тональные поверхности, плывущие фигуры и ноль 1px-рамок.", src: "screenshots/md3e.jpg" },
        { name: "baseMD3", desc: "Классический строгий стиль Material 3 из беты 0.5.", src: "screenshots/base-md3.jpg" },
        { name: "Telegram", desc: "Привычный нативный вид Telegram Desktop со всеми функциями MawGram.", src: "screenshots/telegram.jpg" }
      ]
    },
    en: {
      title: "MawGram — Desktop Telegram with Liquid Glass & Material 3 Expressive",
      navStyles: "Modes",
      navFeatures: "Features",
      navCredits: "Source",
      dlShort: "Download",
      heroSub: "Desktop Telegram built on exDesktop with real Liquid Glass, living Material 3 Expressive, and plugins.",
      heroCta: "Download for PC",
      heroFork: "· exDesktop Fork",
      seedLabel: "MD3E Seed",
      stageTitle: "4 UI Modes",
      stageSub: "Switch live between Liquid Glass, borderless tonal MD3E, classic baseMD3, and native Telegram.",
      f1Tag: "Liquid Glass · Tonal MD3E",
      f1Title: "Frosted glass & live tonal palette",
      f1Body: "ComputeMd3Palette derives calm tonal surfaces from any accent color without neon oversaturation — both in pure MD3E and layered over frosted Liquid Glass.",
      gMsg1: "Layers separate purely through tone & blur — zero harsh 1px borders.",
      gMsg2: "Pick any accent seed above — the whole site re-themes live like the app ✨",
      gPlaceholder: "Hover the send button →",
      f2Tag: "ExdSpring · Scalloped UI",
      f2Title: "Living controls you can feel",
      f2Body: "10-petal scalloped active folder cookie, spring toggles with subtle squish, wavy media slider track, and 120 Hz Smooth Scrolling built directly into the client.",
      t1Title: "ExdSpring physics",
      t1Sub: "120 Hz Smooth Scrolling & overshoot",
      t2Title: "Quick Chat Bar",
      t2Sub: "Instant chat jumps & Messenger Cat",
      waveTitle: "Squiggly Media Slider",
      f3Tag: "AyuGram · Plugins · Proxy",
      f3Title: "Everything built right in",
      f3Body: "Unlimited accounts, password-paste warnings, sandboxed plugins with local PluginGuard scanning, and built-in WebSocket proxy — ready out of the box.",
      b1Title: "AyuGram Privacy",
      b1Sub: "Ghost mode, deleted & edit history, Streamer Mode",
      b1Tag: "Local",
      b2Title: "Plugins & PluginGuard",
      b2Sub: ".plugin, .elyx, .eaf formats + local security scanner",
      b2Tag: "Sandboxed",
      b3Title: "tg-ws-proxy & Auto-Updates",
      b3Sub: "Faster media downloads & SHA-256 verified updates",
      dlTitle: "Download MawGram",
      setupSub: "Windows Installer",
      portableSub: "Portable Build",
      tgSub: "Channel & Updates",
      copy: "Copy",
      copied: "Copied!",
      dlCaption: "Every release is SHA-256 verified and preserves tdata/, extera_config.json, and plugins/.",
      creditsTitle: "Open Source & Attribution",
      cParent: "Parent Project",
      cAuthor: "MawGram Author",
      footerCopy: "MawGram · GNU General Public License v3.0 · Fork of exDesktop",
      fChannel: "Channel",
      fChat: "Chat",
      fIssues: "Issues",
      slides: [
        { name: "Glass + MD3E", desc: "Frosted translucent panels over live wallpaper, floating bubbles, and soft blur.", src: "screenshots/glass-md3e.jpg" },
        { name: "MD3E", desc: "Calm tonal surfaces, drifting scalloped shapes, and zero 1px borders.", src: "screenshots/md3e.jpg" },
        { name: "baseMD3", desc: "Classic structured Material 3 style from beta 0.5.", src: "screenshots/base-md3.jpg" },
        { name: "Telegram", desc: "Familiar native Telegram Desktop look with all MawGram features intact.", src: "screenshots/telegram.jpg" }
      ]
    }
  };

  let lang = localStorage.getItem("maw_lang") || "ru";
  let activeSlide = 0;
  let slideTimer = null;

  /* --------------------------------------------------------------------------
     4. Real Wavy Squiggly MediaSlider (ui/widgets/continuous_sliders.cpp)
     -------------------------------------------------------------------------- */
  function initSquigglySlider() {
    const input = $("#squiggly-input");
    const wavePath = $("#sq-wave");
    const restLine = $("#sq-track-rest");
    const thumb = $("#sq-thumb");
    const pct = $("#wave-pct");
    if (!input || !wavePath) return;

    let phase = 0;
    const W = 260, PAD_L = 6, PAD_R = 254, CY = 12;

    function draw() {
      const val = Number(input.value);
      const frac = val / 100;
      const thumbX = PAD_L + (PAD_R - PAD_L) * frac;
      const waveEnd = Math.max(PAD_L + 4, thumbX - 8);

      // Sine wave path for active left half
      let d = "";
      const step = 3;
      const amp = 3.2;
      const freq = 0.24;
      for (let x = PAD_L; x <= waveEnd; x += step) {
        const y = CY + Math.sin(x * freq - phase) * amp;
        d += (x === PAD_L ? `M${x.toFixed(1)},${y.toFixed(2)}` : `L${x.toFixed(1)},${y.toFixed(2)}`);
      }
      wavePath.setAttribute("d", d);

      // Straight track for remaining right half
      const restStart = Math.min(PAD_R, thumbX + 9);
      restLine.setAttribute("x1", restStart.toFixed(1));
      restLine.setAttribute("x2", String(PAD_R));

      // Vertical pill thumb (authentic MD3E MediaSlider handle)
      thumb.setAttribute("x", (thumbX - 2.5).toFixed(1));
      pct.textContent = `${val}%`;
    }

    input.addEventListener("input", draw);
    draw();

    if (!reduced()) {
      function tick() {
        phase += 0.055;
        draw();
        requestAnimationFrame(tick);
      }
      requestAnimationFrame(tick);
    }
  }

  /* --------------------------------------------------------------------------
     5. Protruding 4-Style Stage Switcher + Lightbox
     -------------------------------------------------------------------------- */
  function setSlide(idx) {
    activeSlide = idx;
    const d = I18N[lang];
    $$(".protruding-tab").forEach((t, i) => t.setAttribute("aria-selected", String(i === idx)));
    $$(".protruding-slide").forEach((s, i) => s.classList.toggle("active", i === idx));
    $$(".p-dot").forEach((dot, i) => dot.setAttribute("aria-selected", String(i === idx)));
    const desc = $("#protruding-desc");
    if (desc) desc.textContent = d.slides[idx].desc;
  }

  function resetSlideTimer() {
    clearInterval(slideTimer);
    if (reduced()) return;
    slideTimer = setInterval(() => setSlide((activeSlide + 1) % 4), 5600);
  }

  function openLightbox(idx) {
    const dlg = $("#lightbox");
    const slide = I18N[lang].slides[idx];
    dlg.dataset.idx = String(idx);
    $("#lb-img").src = slide.src;
    $("#lb-img").alt = slide.name;
    $("#lb-title").textContent = slide.name;
    if (!dlg.open) dlg.showModal();
  }

  /* --------------------------------------------------------------------------
     6. Scroll Choreography (3D Window Straightening + Subtle Background Parallax)
     -------------------------------------------------------------------------- */
  function initScroll() {
    const topbar = $("#topbar");
    const mockup = $("#desktop-frame");
    const protruding = $(".protruding-card");
    const banner = $(".dark-banner");
    const s1 = $("#bg-amoeba");
    const s2 = $("#bg-cookie");
    const s3 = $("#bg-flower");

    let raf = null;
    function update() {
      raf = null;
      const y = window.scrollY;
      topbar.classList.toggle("scrolled", y > 20);
      if (reduced()) return;

      if (mockup) {
        const p = clamp(y / 360, 0, 1);
        mockup.style.setProperty("--mock-rx", `${((1 - p) * 5.2).toFixed(2)}deg`);
        mockup.style.setProperty("--mock-s", (0.97 + p * 0.03).toFixed(4));
        mockup.style.setProperty("--mock-y", `${(-p * 12).toFixed(1)}px`);
      }

      // Layered parallax lift on protruding style card as you scroll past
      if (protruding && banner && window.innerWidth > 960) {
        const rect = banner.getBoundingClientRect();
        const vh = window.innerHeight || 900;
        const progress = clamp((vh - rect.top) / (vh + rect.height), 0, 1);
        protruding.style.setProperty("--card-y", `${((0.5 - progress) * 26).toFixed(1)}px`);
      }

      if (s1) s1.style.marginTop = `${(-y * 0.055).toFixed(1)}px`;
      if (s2) s2.style.marginBottom = `${(-y * 0.045).toFixed(1)}px`;
      if (s3) s3.style.marginTop = `${(y * 0.03).toFixed(1)}px`;
    }

    window.addEventListener("scroll", () => {
      if (!raf) raf = requestAnimationFrame(update);
    }, { passive: true });
    update();
  }

  /* Liquid Glass cursor specular reflection + subtle 3D window tilt */
  function initGlassMotion() {
    if (reduced() || !window.matchMedia("(pointer: fine)").matches) return;

    $$(".protruding-card, .features-shell, .md3-playground, .store-pill, .bento-pill").forEach(el => {
      el.addEventListener("pointermove", e => {
        const r = el.getBoundingClientRect();
        el.style.setProperty("--gx", `${(e.clientX - r.left).toFixed(1)}px`);
        el.style.setProperty("--gy", `${(e.clientY - r.top).toFixed(1)}px`);
        el.style.setProperty("--glare-a", "1");
      }, { passive: true });
      el.addEventListener("pointerleave", () => {
        el.style.setProperty("--glare-a", "0");
      });
    });

    const win = $("#desktop-frame");
    if (win) {
      win.addEventListener("pointermove", e => {
        const r = win.getBoundingClientRect();
        const nx = (e.clientX - r.left) / r.width - 0.5;
        const ny = (e.clientY - r.top) / r.height - 0.5;
        win.style.setProperty("--tilt-y", `${(nx * 4.4).toFixed(2)}deg`);
        win.style.setProperty("--tilt-x", `${(-ny * 3.4).toFixed(2)}deg`);
      }, { passive: true });
      win.addEventListener("pointerleave", () => {
        win.style.setProperty("--tilt-y", "0deg");
        win.style.setProperty("--tilt-x", "0deg");
      });
    }
  }

  function initReveal() {
    const els = $$(".reveal");
    if (reduced() || !("IntersectionObserver" in window)) {
      els.forEach(el => el.classList.add("is-visible"));
      return;
    }
    const io = new IntersectionObserver(entries => {
      entries.forEach(entry => {
        if (entry.isIntersecting) {
          entry.target.classList.add("is-visible");
          io.unobserve(entry.target);
        }
      });
    }, { threshold: 0.10, rootMargin: "0px 0px -36px 0px" });
    els.forEach(el => io.observe(el));
  }

  /* --------------------------------------------------------------------------
     7. Language + GitHub Releases Hydration
     -------------------------------------------------------------------------- */
  function applyLang(l) {
    lang = l;
    localStorage.setItem("maw_lang", l);
    document.documentElement.lang = l;
    const d = I18N[l];
    document.title = d.title;

    $("#btn-ru").setAttribute("aria-pressed", String(l === "ru"));
    $("#btn-en").setAttribute("aria-pressed", String(l === "en"));

    $$("[data-i18n]").forEach(el => {
      const k = el.dataset.i18n;
      if (d[k] !== undefined) el.textContent = d[k];
    });
    setSlide(activeSlide);
  }

  async function hydrateRelease() {
    try {
      const res = await fetch("https://api.github.com/repos/mawwki/MawGram/releases", {
        headers: { Accept: "application/vnd.github+json" }
      });
      if (!res.ok) return;
      const list = await res.json();
      const rel = Array.isArray(list) ? list[0] : list;
      if (!rel || !rel.tag_name) return;

      $("#live-ver").textContent = rel.tag_name;
      const assets = rel.assets || [];
      const setup = assets.find(a => /setup/i.test(a.name) && /\.exe$/i.test(a.name));
      const zip = assets.find(a => /portable/i.test(a.name) && /\.zip$/i.test(a.name))
               || assets.find(a => /\.zip$/i.test(a.name));

      if (setup) {
        $("#dl-setup-pill").href = setup.browser_download_url;
        const mb = (setup.size / 1048576).toFixed(1);
        $("#setup-meta").textContent = `${rel.tag_name} · ${mb} MB`;
      }
      if (zip) {
        $("#dl-portable-pill").href = zip.browser_download_url;
        const mb = (zip.size / 1048576).toFixed(1);
        $("#portable-meta").textContent = `${rel.tag_name} · ${mb} MB`;
      }
    } catch {
      /* Offline fallback stays clean */
    }
  }

  /* --------------------------------------------------------------------------
     8. Init Everything
     -------------------------------------------------------------------------- */
  document.addEventListener("DOMContentLoaded", () => {
    injectClientShapes();
    applyMd3Seed("#A6979C");
    applyLang(lang);
    initReveal();
    initScroll();
    initGlassMotion();
    initSquigglySlider();
    resetSlideTimer();
    hydrateRelease();

    $("#btn-ru").addEventListener("click", () => applyLang("ru"));
    $("#btn-en").addEventListener("click", () => applyLang("en"));

    // Live MD3E Seed Switcher (re-themes entire site via ComputeMd3Palette!)
    $$(".seed-dot").forEach(btn => {
      btn.addEventListener("click", () => {
        $$(".seed-dot").forEach(b => b.setAttribute("aria-pressed", String(b === btn)));
        applyMd3Seed(btn.dataset.seed);
      });
    });

    // Style tabs & dots
    $$(".protruding-tab").forEach((b, i) => b.addEventListener("click", () => {
      setSlide(i);
      resetSlideTimer();
    }));
    $$(".p-dot").forEach((b, i) => b.addEventListener("click", () => {
      setSlide(i);
      resetSlideTimer();
    }));

    // Lightbox triggers
    const open0 = () => openLightbox(0);
    const openCur = () => openLightbox(activeSlide);
    $("#desktop-frame").addEventListener("click", open0);
    $("#desktop-frame").addEventListener("keydown", e => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); open0(); } });
    $("#protruding-viewport").addEventListener("click", openCur);
    $("#protruding-viewport").addEventListener("keydown", e => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); openCur(); } });

    const dlg = $("#lightbox");
    $("#lb-close").addEventListener("click", () => dlg.close());
    $("#lb-prev").addEventListener("click", () => openLightbox((Number(dlg.dataset.idx || 0) + 3) % 4));
    $("#lb-next").addEventListener("click", () => openLightbox((Number(dlg.dataset.idx || 0) + 1) % 4));
    dlg.addEventListener("click", e => { if (e.target === dlg) dlg.close(); });

    // Interactive 10-petal Cookie Nav Rail
    $$(".cookie-btn").forEach(btn => {
      btn.addEventListener("click", () => {
        $$(".cookie-btn").forEach(b => b.setAttribute("aria-pressed", String(b === btn)));
      });
    });

    // Interactive MD3E Spring Toggles
    $$(".md3-toggle").forEach(sw => {
      sw.addEventListener("click", () => {
        sw.setAttribute("aria-checked", String(sw.getAttribute("aria-checked") !== "true"));
      });
    });

    // Interactive Send FAB tap bounce
    const fab = $("#demo-fab");
    if (fab) {
      fab.addEventListener("click", () => {
        const out = $("#g-msg-out");
        if (out) {
          out.style.transform = "scale(1.04)";
          setTimeout(() => { out.style.transform = ""; }, 260);
        }
      });
    }

    // Copy install.sh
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
