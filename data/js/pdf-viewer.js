(async () => {
    const PDFJS = 'about:pdfjs/';
    const DATA_DIRS = { cMapUrl: 'cmaps/', standardFontDataUrl: 'standard_fonts/' };
    const byId = id => document.getElementById(id);
    const pagesEl = byId('pages');
    const statusEl = byId('status');
    const fail = message => {
        statusEl.textContent = message;
        statusEl.hidden = false;
    };
    let opened = false;
    const failUnopened = () => {
        if (!opened && byId('password').hidden)
            fail('This PDF could not be displayed.');
    };
    window.addEventListener('unhandledrejection', failUnopened);
    setTimeout(failUnopened, 20000);

    class InstalledDataFactory {
        async fetch({ kind, filename }) {
            const file = (DATA_DIRS[kind] || '') + filename;
            const module = await import(PDFJS + file, { with: { type: 'text' } });
            return Uint8Array.fromBase64(module.default);
        }
    }

    const askPassword = (retry, submit) => {
        const box = byId('password');
        const input = byId('password-input');
        const accept = () => {
            box.hidden = true;
            statusEl.hidden = true;
            submit(input.value);
        };
        fail(retry ? 'Incorrect password. Try again.'
                   : 'This PDF is password-protected.');
        box.hidden = false;
        input.value = '';
        input.focus();
        byId('password-ok').onclick = accept;
        input.onkeydown = ev => { if (ev.key === 'Enter') accept(); };
    };

    let pdfjs, pdf;
    const startWorker = () => {
        const source = 'await import(' +
            JSON.stringify(PDFJS + 'pdf.worker.min.mjs') + ');';
        const url = URL.createObjectURL(
            new Blob([source], { type: 'text/javascript' }));
        const worker = new Worker(url, { type: 'module' });
        return new Promise((resolve, reject) => {
            worker.addEventListener('message', () => resolve(worker),
                                    { once: true });
            worker.addEventListener('error', reject, { once: true });
        });
    };
    const workerStarted = Promise.try(startWorker).catch(() => null);
    try {
        pdfjs = await import(PDFJS + 'pdf.min.mjs');
        pdfjs.GlobalWorkerOptions.workerSrc = PDFJS + 'pdf.worker.min.mjs';
        const port = await workerStarted;
        const loading = pdfjs.getDocument({
            data: Uint8Array.fromBase64(byId('pdf-data').textContent),
            worker: port ? pdfjs.PDFWorker.create({ port }) : undefined,
            BinaryDataFactory: InstalledDataFactory,
            cMapUrl: PDFJS + DATA_DIRS.cMapUrl,
            cMapPacked: true,
            standardFontDataUrl: PDFJS + DATA_DIRS.standardFontDataUrl,
            wasmUrl: PDFJS,
            useSystemFonts: false,
            useWorkerFetch: false,
            isEvalSupported: false,
            isOffscreenCanvasSupported: false,
            isImageDecoderSupported: false,
            enableXfa: false,
            stopAtErrors: false,
        });
        loading.onPassword = (submit, reason) =>
            askPassword(reason === pdfjs.PasswordResponses.INCORRECT_PASSWORD,
                        submit);
        pdf = await loading.promise;
    } catch (e) {
        fail('This PDF could not be displayed.');
        return;
    }
    opened = true;
    byId('pdf-data').remove();

    const MAX_CANVAS_SIDE = 16384;
    const MAX_CANVAS_AREA = 32 * 1024 * 1024;
    const ACTUAL_SIZE = 96 / 72;
    const AUTO_SCALE_LIMIT = 1.25 * ACTUAL_SIZE;
    const ZOOM_STEP = 1.25;
    const ZOOM_MIN = 0.25;
    const ZOOM_MAX = 5;
    const PRINT_SCALE = 150 / 72;
    const PRINT_PAGE_LIMIT = 500;
    let zoom = 1;
    let fitWidth = false;
    const outputScale = () => Math.min(window.devicePixelRatio || 1, 2);
    const availableWidth = () => Math.max(320, document.body.clientWidth - 32);
    const clampScale = (scale, size, ratio) =>
        Math.min(scale, MAX_CANVAS_SIDE / ratio / size.width,
                 MAX_CANVAS_SIDE / ratio / size.height,
                 Math.sqrt(MAX_CANVAS_AREA / (ratio * ratio) /
                           (size.width * size.height)));
    const viewScale = (size, width = availableWidth()) => {
        const widthScale = width / size.width;
        const base = fitWidth ? widthScale
                              : Math.min(widthScale, AUTO_SCALE_LIMIT);
        return clampScale(base * zoom, size, outputScale());
    };

    const naturalSize = page => {
        const view = page.getViewport({ scale: 1 });
        return { width: view.width, height: view.height };
    };
    const first = await pdf.getPage(1);
    const sizes = [naturalSize(first)];
    const sizeOf = index => sizes[index] || sizes[0];
    const slots = [];
    const slotList = document.createDocumentFragment();
    for (let n = 1; n <= pdf.numPages; n++) {
        const slot = document.createElement('div');
        slot.className = 'page';
        slot.dataset.page = String(n);
        slotList.appendChild(slot);
        slots.push(slot);
    }
    const sizeSlot = (index, width) => {
        const size = sizeOf(index);
        const scale = viewScale(size, width);
        const style = slots[index].style;
        style.width = Math.floor(size.width * scale) + 'px';
        style.height = Math.floor(size.height * scale) + 'px';
        style.setProperty('--scale-factor', String(scale));
        style.setProperty('--total-scale-factor', String(scale));
        return scale;
    };
    const sizeAllSlots = () => {
        const width = availableWidth();
        for (let i = 0; i < slots.length; i++) sizeSlot(i, width);
    };
    sizeAllSlots();
    pagesEl.appendChild(slotList);

    const addText = (slot, page, job) => {
        const textDiv = document.createElement('div');
        textDiv.className = 'textLayer';
        slot.appendChild(textDiv);
        job.text = new pdfjs.TextLayer({
            textContentSource: page.streamTextContent(),
            container: textDiv,
            viewport: page.getViewport({ scale: 1 }),
        });
        return job.text.render();
    };

    const addLinks = async (page, viewport, slot, job) => {
        const layer = document.createElement('div');
        layer.className = 'linkLayer';
        for (const a of await page.getAnnotations()) {
            if (a.subtype !== 'Link' || !a.rect) continue;
            const [x1, y1] = viewport.convertToViewportPoint(a.rect[0], a.rect[1]);
            const [x2, y2] = viewport.convertToViewportPoint(a.rect[2], a.rect[3]);
            const link = document.createElement('a');
            link.style.left = Math.min(x1, x2) + 'px';
            link.style.top = Math.min(y1, y2) + 'px';
            link.style.width = Math.abs(x2 - x1) + 'px';
            link.style.height = Math.abs(y2 - y1) + 'px';
            if (a.url && /^(https?|mailto):/i.test(a.url)) {
                link.href = a.url;
                link.rel = 'noopener noreferrer';
            } else if (a.dest) {
                link.href = '#';
                link.addEventListener('click', async ev => {
                    ev.preventDefault();
                    const dest = typeof a.dest === 'string'
                        ? await pdf.getDestination(a.dest) : a.dest;
                    if (!dest) return;
                    const index = typeof dest[0] === 'object'
                        ? await pdf.getPageIndex(dest[0]) : dest[0];
                    if (slots[index]) slots[index].scrollIntoView();
                });
            } else {
                continue;
            }
            layer.appendChild(link);
        }
        if (!job.cancelled) slot.appendChild(layer);
    };

    const queued = new Set();
    let active = null;

    const release = slot => {
        queued.delete(slot);
        if (active && active.slot === slot) {
            active.cancelled = true;
            if (active.task) active.task.cancel();
            if (active.text) active.text.cancel();
        }
        slot.replaceChildren();
        delete slot.dataset.state;
        delete slot.dataset.error;
    };

    const releaseKeepingPreview = slot => {
        const preview = slot.querySelector(
            slot.dataset.state === 'done' ? 'canvas' : 'canvas.preview');
        release(slot);
        if (!preview) return;
        preview.className = 'preview';
        slot.appendChild(preview);
    };

    const distanceFromView = slot => {
        const box = slot.getBoundingClientRect();
        if (box.bottom < 0) return -box.bottom;
        return Math.max(0, box.top - window.innerHeight);
    };

    const render = async slot => {
        const job = { slot, cancelled: false, task: null, text: null };
        active = job;
        slot.dataset.state = 'rendering';
        const index = Number(slot.dataset.page) - 1;
        try {
            const page = await pdf.getPage(index + 1);
            if (job.cancelled) return;
            sizes[index] = naturalSize(page);
            const viewport = page.getViewport({ scale: sizeSlot(index) });
            const ratio = outputScale();
            const preview = slot.querySelector('canvas');
            const canvas = document.createElement('canvas');
            canvas.width = Math.floor(viewport.width * ratio);
            canvas.height = Math.floor(viewport.height * ratio);
            if (!preview) slot.appendChild(canvas);
            job.task = page.render({
                canvas,
                canvasContext: canvas.getContext('2d'),
                viewport,
                transform: ratio !== 1 ? [ratio, 0, 0, ratio, 0, 0] : null,
            });
            const painted = job.task.promise.then(() => {
                if (preview && !job.cancelled) preview.replaceWith(canvas);
            });
            await Promise.all([painted, addText(slot, page, job),
                               addLinks(page, viewport, slot, job)]);
            if (job.cancelled) return;
            page.cleanup();
            slot.dataset.state = 'done';
        } catch (e) {
            if (job.cancelled) return;
            release(slot);
            slot.dataset.state = 'failed';
            slot.dataset.error = String(e && e.message || e);
            const note = document.createElement('p');
            note.className = 'pageError';
            note.textContent = 'This page could not be displayed.';
            slot.appendChild(note);
        } finally {
            active = null;
            renderNext();
        }
    };

    const renderNext = () => {
        if (active) return;
        let next = null;
        let nearest = Infinity;
        for (const slot of queued) {
            const distance = distanceFromView(slot);
            if (distance >= nearest) continue;
            next = slot;
            nearest = distance;
        }
        if (!next) return;
        queued.delete(next);
        render(next);
    };

    const request = slot => {
        if (slot.dataset.state) return;
        slot.dataset.state = 'queued';
        queued.add(slot);
        renderNext();
    };
    const pending = slot => slot.dataset.state === 'queued' ||
                            slot.dataset.state === 'rendering';

    const nearby = new IntersectionObserver(entries => {
        for (const entry of entries) {
            if (entry.isIntersecting) request(entry.target);
            else if (pending(entry.target)) release(entry.target);
        }
    }, { rootMargin: '600px 0px' });
    const retained = new IntersectionObserver(entries => {
        for (const entry of entries) {
            const slot = entry.target;
            const preview = !slot.dataset.state && slot.firstChild;
            if (!entry.isIntersecting &&
                (slot.dataset.state === 'done' || preview))
                release(slot);
        }
    }, { rootMargin: '4000px 0px' });
    for (const slot of slots) {
        nearby.observe(slot);
        retained.observe(slot);
    }

    const pause = () => new Promise(resolve => setTimeout(resolve, 0));

    const currentPage = () => {
        let low = 0;
        let high = slots.length - 1;
        while (low < high) {
            const middle = (low + high) >> 1;
            if (slots[middle].getBoundingClientRect().bottom > 48)
                high = middle;
            else
                low = middle + 1;
        }
        return low;
    };
    const showPosition = () => {
        byId('page-number').textContent =
            (currentPage() + 1) + ' / ' + slots.length;
    };
    const showZoom = () => {
        byId('zoom-level').textContent =
            Math.round(viewScale(sizes[0]) / ACTUAL_SIZE * 100) + '%';
    };
    const renderAround = index => {
        const limit = window.innerHeight + 600;
        for (let i = index; i >= 0 &&
             slots[i].getBoundingClientRect().bottom > -600; i--)
            request(slots[i]);
        for (let i = index + 1; i < slots.length &&
             slots[i].getBoundingClientRect().top < limit; i++)
            request(slots[i]);
    };
    const relayout = () => {
        const anchor = currentPage();
        for (const slot of slots) releaseKeepingPreview(slot);
        sizeAllSlots();
        slots[anchor].scrollIntoView();
        showZoom();
        byId('page-number').textContent = (anchor + 1) + ' / ' + slots.length;
        renderAround(anchor);
    };
    const setZoom = (next, fit) => {
        zoom = Math.min(ZOOM_MAX, Math.max(ZOOM_MIN, next));
        fitWidth = fit;
        relayout();
    };
    byId('zoom-in').onclick = () => setZoom(zoom * ZOOM_STEP, fitWidth);
    byId('zoom-out').onclick = () => setZoom(zoom / ZOOM_STEP, fitWidth);
    byId('zoom-fit').onclick = () => setZoom(1, !fitWidth);

    const pageText = [];
    const textOf = async index => {
        if (pageText[index] === undefined) {
            const page = await pdf.getPage(index + 1);
            const content = await page.getTextContent();
            const parts = content.items.map(item => item.str || '');
            pageText[index] = (parts.join(' ') + '\n' + parts.join(''))
                .toLowerCase();
            if (!slots[index].dataset.state) page.cleanup();
        }
        return pageText[index];
    };
    const findInput = byId('find');
    const findStatus = byId('find-status');
    let found = { query: '', index: -1 };
    let searching = false;
    const markMatches = (slot, query) => {
        for (const span of pagesEl.querySelectorAll('.textLayer .found'))
            span.classList.remove('found');
        let firstMatch = null;
        for (const span of slot.querySelectorAll('.textLayer span')) {
            if (!span.textContent.toLowerCase().includes(query)) continue;
            span.classList.add('found');
            firstMatch = firstMatch || span;
        }
        if (firstMatch) firstMatch.scrollIntoView({ block: 'center' });
    };
    const showMatch = async (index, query) => {
        const slot = slots[index];
        slot.scrollIntoView();
        request(slot);
        for (let tries = 0; tries < 200 && pending(slot); tries++)
            await new Promise(resolve => setTimeout(resolve, 50));
        markMatches(slot, query);
    };
    const find = async direction => {
        const query = findInput.value.trim().toLowerCase();
        if (!query || searching) return;
        searching = true;
        const from = query === found.query ? found.index + direction
                                           : currentPage();
        findStatus.textContent = '…';
        try {
            for (let step = 0; step < slots.length; step++) {
                const index = (((from + direction * step) % slots.length) +
                               slots.length) % slots.length;
                if (!(await textOf(index)).includes(query)) continue;
                found = { query, index };
                findStatus.textContent = 'Page ' + (index + 1);
                await showMatch(index, query);
                return;
            }
            found = { query: '', index: -1 };
            findStatus.textContent = 'Not found';
            for (const span of pagesEl.querySelectorAll('.textLayer .found'))
                span.classList.remove('found');
        } finally {
            searching = false;
        }
    };
    findInput.onkeydown = ev => {
        if (ev.key === 'Enter') find(ev.shiftKey ? -1 : 1);
    };
    byId('find-next').onclick = () => find(1);

    const printPages = byId('print-pages');
    const clearPrintPages = () => {
        for (const img of printPages.querySelectorAll('img'))
            URL.revokeObjectURL(img.src);
        printPages.replaceChildren();
        document.body.classList.remove('printing');
    };
    const printButton = byId('print');
    printButton.onclick = async () => {
        if (printButton.disabled) return;
        printButton.disabled = true;
        clearPrintPages();
        const count = Math.min(pdf.numPages, PRINT_PAGE_LIMIT);
        try {
            for (let n = 1; n <= count; n++) {
                printButton.textContent = n + ' / ' + count;
                const page = await pdf.getPage(n);
                const size = naturalSize(page);
                const viewport = page.getViewport({
                    scale: clampScale(PRINT_SCALE, size, 1),
                });
                const canvas = document.createElement('canvas');
                canvas.width = Math.floor(viewport.width);
                canvas.height = Math.floor(viewport.height);
                await page.render({
                    canvas,
                    canvasContext: canvas.getContext('2d'),
                    viewport,
                    intent: 'print',
                }).promise;
                const blob = await new Promise(done => canvas.toBlob(done));
                canvas.width = canvas.height = 0;
                const sheet = document.createElement('div');
                sheet.className = 'printPage';
                const img = document.createElement('img');
                img.src = URL.createObjectURL(blob);
                img.style.width = (size.width / 72) + 'in';
                sheet.appendChild(img);
                printPages.appendChild(sheet);
                if (!slots[n - 1].dataset.state) page.cleanup();
            }
            document.body.classList.add('printing');
            document.body.dataset.printReady = String(count);
            await pause();
            window.print();
        } finally {
            printButton.textContent = 'Print';
            printButton.disabled = false;
        }
    };

    let laidOutWidth = availableWidth();
    let resizeTimer = 0;
    window.addEventListener('resize', () => {
        clearTimeout(resizeTimer);
        resizeTimer = setTimeout(() => {
            if (availableWidth() === laidOutWidth) return;
            laidOutWidth = availableWidth();
            relayout();
        }, 150);
    });
    let positionQueued = false;
    window.addEventListener('scroll', () => {
        if (positionQueued) return;
        positionQueued = true;
        requestAnimationFrame(() => {
            positionQueued = false;
            showPosition();
        });
    }, { passive: true });
    showZoom();
    showPosition();
    byId('toolbar').hidden = false;

    const requested = /(?:^|[#&])page=(\d+)/.exec(location.hash);
    const start = requested ? slots[Number(requested[1]) - 1] : null;
    if (start) start.scrollIntoView();

    const info = await pdf.getMetadata().catch(() => null);
    const title = info && info.info && info.info.Title;
    if (title) document.title = title;
})();
