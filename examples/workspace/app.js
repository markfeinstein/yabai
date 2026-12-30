'use strict';
const get = id => document.getElementById(id);
const surface = get('screen');
let selected = null;
let plan = {layout:'bsp', root:{split:'vertical', ratio:.58, children:[
    {slots:[1], order:[0]},
    {split:'horizontal', ratio:.5, children:[{slots:[2],order:[0]}, {slots:[3],order:[0]}]}
]}};

function draw(node) {
    const tile = document.createElement('div');
    tile.className = 'tile';
    if (node.slots) {
        tile.classList.add('leaf');
        if (['rows','accordion_vertical','stack','bsp'].includes(plan.layout)) tile.classList.add('down');
        for (const id of node.slots) {
            const button = document.createElement('button');
            button.textContent = 'slot-' + id;
            button.setAttribute('aria-pressed', String(selected === id));
            button.onclick = () => {
                if (selected === null) selected = id;
                else { swap(plan, selected, id); selected = null; }
                render();
            };
            tile.append(button);
        }
    } else {
        if (node.split === 'horizontal') tile.classList.add('down');
        const [first, second] = node.children.map(draw);
        const slider = document.createElement('input');
        Object.assign(slider, {type:'range', min:10, max:90, value:node.ratio * 100});
        slider.setAttribute('aria-label','Split percentage');
        const resize = () => {
            first.style.flexGrow = node.ratio;
            second.style.flexGrow = 1 - node.ratio;
            slider.title = Math.round(node.ratio * 100) + '%';
        };
        slider.oninput = () => { node.ratio = slider.valueAsNumber / 100; resize(); };
        slider.onpointerdown = event => {
            event.preventDefault();
            slider.setPointerCapture(event.pointerId);
        };
        slider.onpointermove = event => {
            if (!slider.hasPointerCapture(event.pointerId)) return;
            const box = tile.getBoundingClientRect();
            const fraction = node.split === 'vertical' ?
                (event.clientX - box.left) / box.width : (event.clientY - box.top) / box.height;
            slider.value = Math.round(fraction * 100);
            slider.oninput();
        };
        resize();
        tile.append(first, slider, second);
    }
    return tile;
}

function render() {
    surface.style.aspectRatio = get('aspect').value;
    surface.style.width = get('aspect').value === '9/16' ? '40%' : '100%';
    surface.replaceChildren(draw(plan.root));
}
get('aspect').onchange = render;
get('file').onchange = async event => {
    const file = event.target.files[0];
    if (!file) return;
    get('save').disabled = true;
    try {
        if (file.size > 4194304) throw Error('Bundle exceeds 4 MiB.');
        const next = importTree(JSON.parse(await file.text()));
        if (file !== get('file').files[0]) return;
        plan = next;
        selected = null;
        render();
        get('status').textContent = plan.layout + ' · Select two slots to swap.';
        get('save').disabled = false;
    } catch (error) {
        get('status').textContent = 'Import failed. Check the tree section and bundle size.';
    }
};
get('save').onclick = () => {
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([JSON.stringify(template(plan))], {type:'application/json'}));
    link.download = 'workspace.json';
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
};
render();
