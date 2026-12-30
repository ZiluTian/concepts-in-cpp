// Shared site logic for the concepts-in-cpp pages (index / primer / dictionary /
// chapters). Every DOM-dependent part is guarded so the same file can load on
// every page: a deck, the runner, the boot terminal, or the chapter list that
// is missing on the current page is simply skipped.
"use strict";

// ---- primer and dictionary flashcards -----------------------------------
function setupDeck(id, name, cardSelector, titleSelector, onShow){
  const deck = document.getElementById(id);
  if(!deck) return; // this page has no such deck
  const cards = [...deck.querySelectorAll(cardSelector)];
  const groups = [...deck.querySelectorAll(':scope > .pgroup')];
  const template = document.getElementById('deck-controls').content.cloneNode(true);
  const controls = template.querySelector('.deck-controls');
  const navigation = template.querySelector('.deck-navigation');
  const chooser = controls.querySelector('select');
  const previous = navigation.querySelector('.deck-prev');
  const next = navigation.querySelector('.deck-next');
  const progress = navigation.querySelector('.deck-progress');
  controls.id = `${id}-controls`;
  chooser.setAttribute('aria-label', `Jump to ${name} card`);
  previous.setAttribute('aria-label', `Previous ${name} card`);
  next.setAttribute('aria-label', `Next ${name} card`);
  const titles = cards.map(card => card.querySelector(titleSelector).textContent.trim());
  const number = index => String(index + 1).padStart(String(cards.length).length, '0');
  titles.forEach((title, index) => chooser.add(new Option(`${number(index)} — ${title}`, index)));

  function showCard(index){
    const active = cards[index];
    cards.forEach(card => { card.hidden = card !== active; });
    groups.forEach(group => { group.hidden = !group.contains(active); });
    chooser.selectedIndex = index;
    progress.textContent = `Card ${number(index)} of ${cards.length}: ${titles[index]}`;
    if(onShow) onShow(active, index);
  }

  function stepCard(direction){
    showCard((chooser.selectedIndex + direction + cards.length) % cards.length);
    deck.scrollIntoView({block:'start', behavior:'instant'});
  }

  chooser.addEventListener('change', () => showCard(chooser.selectedIndex));
  previous.addEventListener('click', () => stepCard(-1));
  next.addEventListener('click', () => stepCard(1));
  deck.classList.add('deck-ready');
  deck.before(controls);
  deck.append(navigation);
  showCard(0);

  if(groups.length){
    function showLinkedGroup(){
      const group = groups.find(part => `#${part.id}` === location.hash);
      if(!group) return;
      showCard(cards.findIndex(card => group.contains(card)));
      controls.scrollIntoView();
      chooser.focus({preventScroll:true});
    }
    window.addEventListener('hashchange', showLinkedGroup);
    const map = document.querySelector('.primer-map');
    if(map) map.addEventListener('click', event => {
      const link = event.target.closest('a');
      if(link?.hash === location.hash && groups.some(group => `#${group.id}` === link.hash) &&
         !event.ctrlKey && !event.metaKey && !event.shiftKey && !event.altKey){
        event.preventDefault();
        showLinkedGroup();
      }
    });
    showLinkedGroup();
  }
}

// ---- runnable primer example: one persistent module, re-seeded per card --
const primerRunner = (() => {
  const runner = document.getElementById('example-runner');
  if(!runner) return { seedFor(){} }; // this page has no runner
  const form = runner.querySelector('form');
  const source = runner.querySelector('textarea');
  const output = runner.querySelector('pre');
  const status = runner.querySelector('[role="status"]');
  const context = runner.querySelector('#runner-example');
  const buttons = form.querySelectorAll('button');
  const prompt = output.textContent;
  const ansi = /\x1b\[[0-9;?]*[ -\/]*[@-~]/g;

  function seedFor(card){
    const example = card?.querySelector('script.card-code');
    if(!example){ runner.hidden = true; return; }
    example.after(runner);
    context.textContent = card.querySelector('.card-title').textContent.trim();
    source.defaultValue = example.textContent;
    source.value = example.textContent;
    output.textContent = prompt;
    status.textContent = '';
    runner.hidden = false;
    runner.open = true;
  }

  form.addEventListener('reset', () => {
    output.textContent = prompt;
    status.textContent = '';
  });

  // Tab inserts one indent level instead of moving focus out of the editor.
  // The examples use four spaces per level, so Tab inserts four spaces and
  // Shift+Tab removes up to four leading spaces from each selected line.
  source.addEventListener('keydown', event => {
    if(event.key !== 'Tab' || event.ctrlKey || event.altKey || event.metaKey) return;
    event.preventDefault();
    const value = source.value;
    const start = source.selectionStart;
    const end = source.selectionEnd;
    if(event.shiftKey){ // outdent: strip up to four leading spaces per line
      const lineStarts = [value.lastIndexOf('\n', start - 1) + 1];
      for(let i = start; i + 1 < end; i++){
        if(value[i] === '\n') lineStarts.push(i + 1);
      }
      let beforeStart = 0;
      let beforeEnd = 0;
      let text = '';
      let last = 0;
      for(const at of lineStarts){
        let n = 0;
        while(n < 4 && value[at + n] === ' ') n++;
        text += value.slice(last, at); // unchanged text before this line's indent
        last = at + n;                 // skip the removed leading spaces
        beforeStart += Math.min(n, Math.max(0, start - at));
        beforeEnd += Math.min(n, Math.max(0, end - at));
      }
      source.value = text + value.slice(last);
      source.selectionStart = start - beforeStart;
      source.selectionEnd = end - beforeEnd;
      return;
    }
    source.setRangeText('    ', start, end, 'end');
  });

  form.addEventListener('submit', async event => {
    event.preventDefault();
    buttons.forEach(button => { button.disabled = true; });
    output.textContent = 'Compiling and running…';
    status.textContent = 'Run in progress';
    try {
      const response = await fetch('https://godbolt.org/api/compiler/g152/compile', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Accept: 'application/json' },
        body: JSON.stringify({
          source: source.value,
          options: {
            userArguments: '-std=c++23 -Wall -Wextra',
            compilerOptions: { executorRequest: true },
            filters: { execute: true, color: false },
          },
        }),
        signal: AbortSignal.timeout(25000),
      });
      if (!response.ok) throw new Error(`Compiler Explorer returned HTTP ${response.status}.`);

      const result = await response.json();
      const diagnostics = [
        ...(result.buildResult?.stdout ?? []),
        ...(result.buildResult?.stderr ?? []),
        ...(result.stdout ?? []),
        ...(result.stderr ?? []),
      ];
      output.textContent = diagnostics.map(line => line.text.replace(ansi, '')).join('\n') || '(No output)';
      if (result.timedOut || result.buildResult?.timedOut) {
        status.textContent = 'Timed out';
      } else {
        status.textContent = result.didExecute ? `Exit code: ${result.code}` : 'Compilation failed';
      }
    } catch (error) {
      output.textContent = `Could not run the example. ${error.message}`;
      status.textContent = 'Runner unavailable';
    } finally {
      buttons.forEach(button => { button.disabled = false; });
    }
  });

  return { seedFor };
})();

// ---- interview rehearsal: click a card to flip it -------------------------
const rehearsalDeck = document.getElementById('rehearsal-deck');
function flipCard(card, flipped){
  card.classList.toggle('flipped', flipped);
  card.querySelector('.rcard-front').inert = flipped;
  card.querySelector('.rcard-back').inert = !flipped;
}
if(rehearsalDeck){
  rehearsalDeck.addEventListener('click', event => {
    if(event.target.closest('a')) return;
    const card = event.target.closest('.rcard');
    if(card) flipCard(card, !card.classList.contains('flipped'));
  });
}

setupDeck('primer-deck', 'primer', '.pcard', '.card-title', primerRunner.seedFor);
setupDeck('dictionary-deck', 'dictionary', '.dentry', '.dterm');
setupDeck('rehearsal-deck', 'rehearsal', '.rcard', '.rtitle', card => flipCard(card, false));

// ---- chapter data -------------------------------------------------------
const CHAPTERS = [
  {n:"01",dir:"01-concepts-geometry",title:"concepts-geometry",theme:"Concepts-driven geometry",
   explain:"A small 2D/3D geometry library (vectors, shapes) used as the vehicle to teach C++20 concepts end to end: what a concept is, how to constrain templates with concept and requires, and why concepts replace brittle SFINAE with readable, compile-time-checkable contracts.",
    learn:["concept / requires","constrained templates","SFINAE vs concepts","overload ranking","structural & opt-in concepts","static_assert proofs"]},
  {n:"02",dir:"02-ranges-stream",title:"ranges-stream",theme:"Ranges data-stream engine",
   explain:"Lazy data processing with ranges: pipelines that only describe work and run nothing until the result is consumed. Includes a custom sliding-window view, wired into the | pipeline exactly like a standard view, to show how the view protocol really works.",
    learn:["lazy vs eager views","view protocol","range_adaptor_closure","views::chunk / join / zip","ranges::to"]},
  {n:"03",dir:"03-coroutines-scheduler",title:"coroutines-scheduler",theme:"Coroutines: a task scheduler",
   explain:"Cooperative concurrency from first principles: a hand-rolled task<T> coroutine type, awaitables (yield / sleep), a ready-queue scheduler with a virtual clock, a structured gather_group, and the pull-based std::generator as the modern counterpoint.",
    learn:["coroutine_handle","symmetric transfer","awaitables","std::generator","task<T>"]},
  {n:"04",dir:"04-consteval-dsl",title:"consteval-dsl",theme:"consteval DSL",
   explain:"Computation moved into the compiler: consteval immediate functions build a compile-time DSL — strings, a type-level AST, a recursive-descent parser, integer sqrt — so the object file contains answers, not the code to find them.",
    learn:["consteval","immediate functions","type-level AST","compile-time parsing","constexpr recursion"]},
  {n:"05",dir:"05-expected-strong-types",title:"expected-strong-types",theme:"std::expected + strong types",
   explain:"Error-as-value the C++23 way: parse with allocation-free from_chars, use distinct types for quantities and IDs, and chain fallible operations with map, and_then, and or_else. The standard spelling for map is transform.",
    learn:["std::expected","std::unexpected","from_chars","newtype / strong types","monadic combinators"]},
  {n:"06",dir:"06-concurrency-lockfree",title:"concurrency-lockfree",theme:"Lock-free SPSC + jthread pool",
   explain:"Real concurrency: a lock-free single-producer/single-consumer ring buffer where the acquire/release memory ordering IS the synchronization, plus a jthread worker pool driven by stop_source / stop_token / stop_callback for cooperative cancellation.",
    learn:["atomics & memory orders","release/acquire handshake","jthread","stop_token / stop_callback","cancellation"]},
  {n:"07",dir:"07-capstone-tinydb",title:"capstone-tinydb",theme:"Capstone: tinydb",
   explain:"The capstone: one fixed-shape table that wears every earlier concept at once — mdspan, spans, std::generator, expected on every fallible op, and a lock-free import queue — each as a different 'front door' to the same storage.",
    learn:["std::mdspan","spans","std::generator","expected everywhere","SPSC + jthread"]},
  {n:"08",dir:"08-resource-management",title:"resource-management",theme:"RAII & resource management",
   explain:"The discipline that answers 'how do you avoid leaking memory / handles / locks?': RAII — acquire in a constructor, release in a destructor — with move-only guards, measurable live counters, custom deleters, and locks treated as resources.",
    learn:["RAII","move-only semantics","unique_ptr custom deleters","shared_ptr / weak_ptr cycles","exception safety"]},
  {n:"09",dir:"09-core-cpp",title:"core-cpp",theme:"Core C++: language, object model & STL",
   explain:"The catch-all deep dive into the language itself: construction/destruction order, copy elision vs NRVO, noexcept moves, UB and bit_cast, casts and keywords, layout/alignment/padding, ODR and linking, lambdas and std::function, floating-point traps, STL internals, and exception-safety guarantees - every claim proven by static_assert or a runtime check.",
    learn:["ctor/dtor order","NRVO & elision","move_if_noexcept","bit_cast & UB","layout/padding","ODR & linking","STL internals","exception safety","security & language safety"]},
  {n:"10",dir:"10-security-cwe",title:"security-cwe",theme:"Security through the CWE Top 25 lens",
   explain:"MITRE's annual ranking of the weaknesses that actually get exploited, expressed as a dependency-free C++ program: the vulnerable shape of each top-25 CWE next to its modern-C++ mitigation - overflow-safe bounds, ownership instead of dangling pointers, division-checked size math, from_chars validation, injection shapes, closed-registry deserialization, TOCTOU, authorization gates, fail-closed secrets. Attacks are simulated: inert payloads against in-process mocks; nothing executes.",
   learn:["CWE Top 25 (2023)","overflow-safe bounds","ownership vs CWE-416","from_chars validation","injection shapes","TOCTOU & atomics","fail-closed secrets"]},
  {n:"11",dir:"11-value-categories",title:"value-categories",theme:"Value categories: the smallest honest probe",
   explain:"A value category is a property of an expression, not a type, so <type_traits> has no query for it: this chapter builds the smallest honest reader - forwarding-reference deduction plus decltype at the call site - and proves every claim twice, with static_assert in the header and always-active run-time checks in the demo and the test.",
   learn:["lvalue / rvalue / xvalue","forwarding references","decltype((x))","dispatch(T&) / dispatch(T&&)","consteval & the constant-expression boundary"]},
 ];

// ---- render chapters ----------------------------------------------------

const ghBase = "https://github.com/ZiluTian/concepts-in-cpp/tree/main/";
const text = value => value.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;');
// ---- in-depth chapter articles (rendered from the book) -----------------
const RAW = "https://raw.githubusercontent.com/ZiluTian/concepts-in-cpp/main/";
const depthEl = document.getElementById('depth-list');
if(depthEl){
  depthEl.innerHTML = CHAPTERS.map(c=>`
    <details class="chapter" id="chapter-${c.n}">
      <summary class="chead">
        <span class="cnum">${c.n}</span>
        <span class="ctitle">${text(c.theme)}</span>
      </summary>
      <div class="overview">
        <a rel="author" href="author.html">Zilu Tian</a> · <a href="${ghBase}${c.dir}">Chapter source</a>
        <p>${text(c.explain)}</p>
        <details><summary>Topics covered</summary><ul>${c.learn.map(t=>`<li>${text(t)}</li>`).join('')}</ul></details>
      </div>
      <div class="cbody" id="cbody-${c.n}"></div>
    </details>`).join('');
}
async function loadChapter(c){
  const body = document.getElementById('cbody-'+c.n);
  if(!body) return;
  if(body.dataset.state) return;
  body.dataset.state = 'loading';
  body.innerHTML = '<p role="status">Loading chapter…</p>';
  try{
    if(!window.marked) throw new Error('marked missing');
    const res = await fetch(RAW + c.dir + '/README.md');
    if(!res.ok) throw new Error('http '+res.status);
    const md = await res.text();
    body.innerHTML = marked.parse(md);
    body.dataset.state = 'loaded';
  }catch(e){
    delete body.dataset.state;
    body.innerHTML = '<p role="status">Could not load this chapter. Use the GitHub link above, or close and reopen the chapter to retry.</p>';
    return;
  }
  body.querySelectorAll('table').forEach(table=>{
    const wrapper = document.createElement('div');
    wrapper.className = 'table-scroll';
    wrapper.tabIndex = 0;
    wrapper.setAttribute('role', 'region');
    wrapper.setAttribute('aria-label', 'Chapter table');
    table.before(wrapper);
    wrapper.append(table);
  });
  if(window.hljs) body.querySelectorAll('pre code').forEach(b=>hljs.highlightElement(b));
}
CHAPTERS.forEach(c=>{
  const chapter = document.getElementById(`chapter-${c.n}`);
  if(!chapter) return; // this page lists no chapters
  chapter.addEventListener('toggle', ()=>{
    if(chapter.open) loadChapter(c);
  });
});

function openLinkedChapter(){
  const chapter = document.getElementById(location.hash.slice(1));
  if(!chapter?.matches('details.chapter')) return;
  chapter.open = true;
  chapter.querySelector('summary').focus({preventScroll:true});
  chapter.scrollIntoView();
}
window.addEventListener('hashchange', openLinkedChapter);
document.addEventListener('click', event=>{
  const link = event.target.closest('a[href^="#chapter-"]');
  // A second click on the current fragment does not fire hashchange.
  if(link && link.hash === location.hash) openLinkedChapter();
});

openLinkedChapter();

// ---- boot terminal typing (front page only) ------------------------------
const BOOT = [
  {p:true,  t:"whoami"},
  {o:true,  t:"c++ interview-prep · a study book"},
  {p:true,  t:"ls chapters/"},
  {o:true,  t:"01-concepts-geometry   02-ranges-stream      03-coroutines-scheduler"},
  {o:true,  t:"04-consteval-dsl       05-expected-strong-types"},
  {o:true,  t:"06-concurrency-lockfree  07-capstone-tinydb    08-resource-management"},
  {o:true,  t:"09-core-cpp            10-security-cwe      11-value-categories"},
  {p:true,  t:"cmake --build build --config Release && ctest"},
  {o:true,  t:"[build] 23/23 targets · 0 errors · 0 warnings", cls:"out"},
  {o:true,  t:"100% tests passed out of 12", cls:"ok"},
  {p:true,  t:".\\build\\08-resource-management\\Release\\demo08.exe"},
  {o:true,  t:"demo08: all in-demo checks passed", cls:"ok"},
  {p:true,  t:"_", cursor:true},
];
const bootEl = document.getElementById('boot');
if(bootEl){
  const reduceMotion = matchMedia('(prefers-reduced-motion: reduce)').matches;
  let li = 0;
  function typeLine(){
    if(li >= BOOT.length) return;
    const b = BOOT[li++];
    const div = document.createElement('div');
    div.className = 'ln';
    if(b.p){
      div.innerHTML = `<span class="prompt"></span><span class="cmd"></span>` +
                      (b.cursor ? `<span class="cursor"></span>` : '');
      bootEl.appendChild(div);
      const cmdEl = div.querySelector('.cmd');
      const text = b.t === "_" ? "" : b.t;
      if(reduceMotion){
        cmdEl.textContent = text;
        typeLine();
        return;
      }
      let ci = 0;
      const tick = ()=>{
        if(ci <= text.length){
          cmdEl.textContent = text.slice(0, ci++);
          setTimeout(tick, 18);
        } else {
          setTimeout(typeLine, b.cursor ? 0 : 240);
        }
      };
      tick();
    } else {
      div.innerHTML = `<span class="${b.cls||'out'}"></span>`;
      bootEl.appendChild(div);
      div.firstChild.textContent = b.t;
      if(reduceMotion) typeLine();
      else setTimeout(typeLine, 130);
    }
  }
  typeLine();
}

// ---- syntax highlighting (graceful if CDN blocked) ----------------------
if(window.hljs){ hljs.highlightAll(); }
const menu = document.getElementById('menu');
function toggleMenu(open){
  menu.setAttribute('aria-expanded',String(open));
}
menu.addEventListener('click',()=>toggleMenu(menu.getAttribute('aria-expanded')!=='true'));
document.addEventListener('click',e=>{if(!menu.contains(e.target))toggleMenu(false)});
document.addEventListener('keydown',e=>{
  if(e.key==='Escape' && menu.getAttribute('aria-expanded')==='true'){
    toggleMenu(false);
    menu.focus();
  }
});
