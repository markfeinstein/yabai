'use strict';

function importTree(bundle) {
    const tree = bundle?.tree?.data;
    const layout = tree?.layout;
    const ids = new Set();
    let count = 0;
    function check(valid) {
        if (!valid) throw Error('Expected a nonempty tiled tree compatible with layout templates.');
    }
    check(bundle?.version === 1 && bundle.tree?.status === 'ok' &&
        ['bsp','stack','columns','rows','scrolling','accordion_horizontal','accordion_vertical'].includes(layout));
    function visit(node) {
        check(++count <= 127 && Array.isArray(node?.children));
        if (node.children.length) {
            check(layout === 'bsp' && node.children.length === 2 && !node.windows?.length &&
                ['vertical','horizontal'].includes(node.split) &&
                Number.isFinite(node.ratio) && node.ratio >= .1 && node.ratio <= .9);
            return {split: node.split, ratio: node.ratio, children: node.children.map(visit)};
        }
        const {windows, order} = node;
        check(Array.isArray(windows) && windows.length && windows.length <= 32 &&
              Array.isArray(order) && windows.length === order.length);
        for (const id of windows) {
            check(Number.isInteger(id) && id > 0 && id <= 0xffffffff && !ids.has(id));
            ids.add(id);
        }
        check(ids.size <= 128 && new Set(order).size === order.length && order.every(id => windows.includes(id)));
        return {slots: windows.slice(), order: order.map(id => windows.indexOf(id))};
    }
    return {layout, root: visit(tree.root)};
}

function swap(plan, a, b) {
    function visit(node) {
        if (node.children) node.children.forEach(visit);
        else node.slots = node.slots.map(id => id === a ? b : id === b ? a : id);
    }
    visit(plan.root);
}

function template(plan) {
    function encode(node) {
        if (node.slots) return {slots: node.slots.map(id => ({mark: 'slot-' + id})), order: node.order};
        return {split: node.split === 'vertical' ? 1 : 2, ratio: node.ratio,
                left: encode(node.children[0]), right: encode(node.children[1])};
    }
    return {version: 1, layout: plan.layout, titles: false, root: encode(plan.root)};
}

if (typeof module !== 'undefined') module.exports = {importTree, swap, template};
