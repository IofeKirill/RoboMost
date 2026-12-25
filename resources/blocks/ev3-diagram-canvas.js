(function (root) {
    'use strict';

    const svgNamespace = 'http://www.w3.org/2000/svg';
    const cell = 24;
    const nodeSize = cell * 2;
    const halfNode = nodeSize / 2;
    const bendRadius = 5;
    const bendHitRadius = 9;
    const commandMime = 'application/x-robomost-diagram-command';

    function svgElement(name, attributes) {
        const element = document.createElementNS(svgNamespace, name);
        for (const key of Object.keys(attributes || {})) {
            element.setAttribute(key, attributes[key]);
        }
        return element;
    }

    function point(x, y) {
        return { x, y };
    }

    function distance(a, b) {
        return Math.hypot(a.x - b.x, a.y - b.y);
    }

    function outputsFor(node) {
        return node.outputs && node.outputs.length ? node.outputs : [{ id: 'next', label: '' }];
    }

    function portOffset(index, count) {
        if (count < 2) return 0;
        const spacing = Math.min(18, (nodeSize - 14) / (count - 1));
        return (index - (count - 1) / 2) * spacing;
    }

    function containsError(errors, id) {
        if (!errors) return false;
        return errors instanceof Set ? errors.has(id) : Array.isArray(errors) && errors.includes(id);
    }

    function bounds(a, b) {
        return {
            left: Math.min(a.x, b.x), right: Math.max(a.x, b.x),
            top: Math.min(a.y, b.y), bottom: Math.max(a.y, b.y)
        };
    }

    function centerOf(position) {
        return point(position.x + halfNode, position.y + halfNode);
    }

    function topLeftOf(center) {
        return point(center.x - halfNode, center.y - halfNode);
    }

    function splitDetails(candidate) {
        if (!candidate) return undefined;
        const { edgeId, index, point, bends } = candidate;
        return { edgeId, index, point, bends };
    }

    function borderPoint(position, origin, target) {
        const dx = target.x - origin.x;
        const dy = target.y - origin.y;
        const horizontal = dx === 0 ? Infinity : (position.x + (dx > 0 ? nodeSize : 0) - origin.x) / dx;
        const vertical = dy === 0 ? Infinity : (position.y + (dy > 0 ? nodeSize : 0) - origin.y) / dy;
        const fraction = Math.min(horizontal, vertical);
        if (!Number.isFinite(fraction)) return point(position.x + nodeSize, origin.y);
        return point(origin.x + dx * fraction, origin.y + dy * fraction);
    }

    function facingEdgeCenter(origin, target) {
        const dx = target.x - origin.x, dy = target.y - origin.y;
        if (Math.abs(dx) >= Math.abs(dy)) return point(origin.x + (dx < 0 ? -halfNode : halfNode), origin.y);
        return point(origin.x, origin.y + (dy < 0 ? -halfNode : halfNode));
    }

    function closestSegment(points, cursor) {
        let nearest = null;
        for (let index = 0; index < points.length - 1; index++) {
            const start = points[index];
            const end = points[index + 1];
            const dx = end.x - start.x;
            const dy = end.y - start.y;
            const square = dx * dx + dy * dy;
            if (!square) continue;
            const projection = ((cursor.x - start.x) * dx + (cursor.y - start.y) * dy) / square;
            const progress = Math.max(0, Math.min(1, projection));
            const position = point(start.x + progress * dx, start.y + progress * dy);
            const gap = distance(cursor, position);
            if (!nearest || gap < nearest.gap) nearest = { index, point: position, gap };
        }
        return nearest;
    }

    function pathData(points) {
        return points.map((entry, index) => `${index ? 'L' : 'M'}${entry.x} ${entry.y}`).join(' ');
    }

    function arrowData(points) {
        const end = points[points.length - 1];
        const previous = points.slice(0, -1).reverse().find(entry => distance(entry, end) > .1);
        if (!previous) return '';
        const length = distance(end, previous);
        const dx = (end.x - previous.x) / length;
        const dy = (end.y - previous.y) / length;
        const wings = 4;
        const arrowLength = Math.min(length, 8);
        return pathData([
            point(end.x - arrowLength * dx + wings * dy, end.y - arrowLength * dy - wings * dx),
            end,
            point(end.x - arrowLength * dx - wings * dy, end.y - arrowLength * dy + wings * dx)
        ]);
    }

    function labelPosition(points) {
        const start = points[0];
        const next = points[1];
        const progress = Math.min(0.5, 34 / (distance(start, next) || 1));
        return point(start.x + (next.x - start.x) * progress + 6, start.y + (next.y - start.y) * progress - 7);
    }

    function midpoint(points) {
        const lengths = points.slice(1).map((end, index) => distance(points[index], end));
        let remaining = lengths.reduce((sum, length) => sum + length, 0) / 2;
        for (const [index, length] of lengths.entries()) {
            if (length && remaining <= length) {
                const start = points[index];
                const end = points[index + 1];
                const progress = remaining / length;
                return point(start.x + (end.x - start.x) * progress, start.y + (end.y - start.y) * progress);
            }
            remaining -= length;
        }
        return points[0];
    }

    function downwardLabelPosition(points, source, labels) {
        const ordinary = labelPosition(points);
        const right = source.x + halfNode + labels.offsetWidth / 2 + 7;
        if (ordinary.x >= right || ordinary.y <= source.y + nodeSize + 4) return ordinary;
        const clearY = source.y + nodeSize + labels.offsetHeight + 18;
        for (let index = 1; index < points.length; index++) {
            const start = points[index - 1];
            const end = points[index];
            const y = Math.max(clearY, start.y + 12);
            if (y < end.y - 4) {
                const progress = (y - start.y) / (end.y - start.y);
                return point(start.x + (end.x - start.x) * progress + 6, y);
            }
        }
        return point(right, ordinary.y);
    }

    class Ev3DiagramCanvas {
        constructor(element, handlers) {
            this.root = element;
            this.handlers = handlers || {};
            this.nodes = new Map();
            this.nodeElements = new Map();
            this.edges = [];
            this.wirePaths = new Map();
            this.view = { x: 0, y: 0, scale: 1 };
            this.selection = null;
            this.gesture = null;
            this.spaceHeld = false;
            this.showGrid = true;
            this.snapToGrid = true;
            this.root.classList.add('ev3-diagram-canvas');
            if (!this.root.hasAttribute('tabindex')) this.root.tabIndex = 0;

            this.world = document.createElement('div');
            this.world.className = 'ev3-diagram-world';
            this.svg = svgElement('svg', { class: 'ev3-diagram-wires' });
            this.wires = svgElement('g');
            this.preview = svgElement('path', { class: 'ev3-diagram-wire-preview', display: 'none' });
            this.previewArrow = svgElement('path', { class: 'ev3-diagram-wire-preview', display: 'none' });
            this.svg.append(this.wires, this.preview, this.previewArrow);
            this.world.appendChild(this.svg);
            this.palettePreview = document.createElement('div');
            this.palettePreview.className = 'ev3-diagram-node ev3-diagram-palette-preview';
            this.palettePreview.setAttribute('aria-hidden', 'true');
            this.palettePreview.hidden = true;
            this.world.appendChild(this.palettePreview);
            this.root.appendChild(this.world);
            this.selectionBox = document.createElement('div');
            this.selectionBox.className = 'ev3-diagram-selection-box';
            this.selectionBox.hidden = true;
            this.root.appendChild(this.selectionBox);

            this.root.addEventListener('pointerdown', event => this.pointerDown(event));
            this.root.addEventListener('pointermove', event => this.pointerMove(event));
            this.root.addEventListener('pointerenter', event => {
                this.pointerPosition = point(event.clientX, event.clientY);
            });
            this.root.addEventListener('pointerleave', () => { this.pointerPosition = null; });
            this.root.addEventListener('pointerup', event => this.pointerUp(event));
            this.root.addEventListener('pointercancel', event => this.cancelGesture(event));
            this.root.addEventListener('lostpointercapture', event => this.cancelGesture(event));
            this.root.addEventListener('contextmenu', event => {
                if (event.target.closest('.inline-property')) return;
                event.preventDefault();
                // A node right-drag draws a wire. Its pointer-up handler distinguishes
                // a click from a drag, even when the browser retargets the menu event.
                if (this.gesture || this.rightDownOnNode || event.target.closest('[data-node-id]')) return;
                this.pointerPosition = point(event.clientX, event.clientY);
                this.emit('onCanvasContextMenu', event, this.pastePosition());
            });
            this.root.addEventListener('dblclick', event => this.editLabel(event));
            this.root.addEventListener('wheel', event => this.wheel(event), { passive: false });
            this.root.addEventListener('dragenter', event => this.dragOver(event));
            this.root.addEventListener('dragover', event => this.dragOver(event));
            this.root.addEventListener('dragleave', event => {
                const frame = this.root.getBoundingClientRect();
                if (!this.root.contains(event.relatedTarget) && (
                    event.clientX < frame.left || event.clientX >= frame.right
                    || event.clientY < frame.top || event.clientY >= frame.bottom)) {
                    this.palettePreview.hidden = true;
                    this.highlightDropEdge(null);
                }
            });
            this.root.addEventListener('drop', event => this.drop(event));
            this.root.addEventListener('keydown', event => this.keyDown(event));
            this.root.addEventListener('keyup', event => {
                if (event.code === 'Space') this.setSpaceHeld(false);
            });
            this.root.addEventListener('blur', () => this.setSpaceHeld(false));

            this.applyView();
        }

        emit(name, ...args) {
            if (typeof this.handlers[name] === 'function') this.handlers[name](...args);
        }

        render(state) {
            this.nodes = new Map((state.nodes || []).map(node => [String(node.id), node]));
            this.edges = state.edges || [];
            this.selection = state.selection || null;
            this.nodeErrors = state.nodeErrors;
            this.edgeErrors = state.edgeErrors;
            this.showGrid = state.showGrid !== false;
            this.snapToGrid = state.snapToGrid !== false;
            this.showLabels = state.showLabels !== false;
            this.root.classList.toggle('ev3-diagram-grid-hidden', !this.showGrid);
            for (const element of this.nodeElements.values()) element.remove();
            this.nodeElements.clear();

            const nodes = document.createDocumentFragment();
            for (const node of this.nodes.values()) {
                nodes.appendChild(this.createNode(node));
            }
            this.world.appendChild(nodes);
            this.drawWires();
        }

        createNode(node) {
            const id = String(node.id);
            const title = node.description ? node.title + ' · ' + node.description : node.title;
            const element = document.createElement('div');
            element.className = 'ev3-diagram-node';
            element.dataset.nodeId = id;
            element.setAttribute('role', 'group');
            element.setAttribute('aria-label', title || 'Блок');
            if (node.color) element.style.setProperty('--diagram-node-fill', node.color);
            element.classList.toggle('is-selected', this.isSelected('node', id));
            element.classList.toggle('is-invalid', Boolean(node.error) || containsError(this.nodeErrors, id));
            element.classList.toggle('is-moving', this.gesture?.kind === 'move'
                && this.gesture.moved && this.gesture.origins.has(id));

            const body = document.createElement('button');
            body.type = 'button';
            body.className = 'ev3-diagram-node-body';
            body.tabIndex = -1;
            body.setAttribute('aria-label', title || 'Блок');
            body.title = title || '';
            this.addIcon(body, node);
            element.appendChild(body);

            const outputs = outputsFor(node);
            outputs.forEach((output, index) => {
                const handle = document.createElement('button');
                handle.type = 'button';
                handle.className = 'ev3-diagram-node-output';
                handle.dataset.outputId = output.id;
                handle.tabIndex = -1;
                handle.title = output.label || 'Соединить с блоком';
                handle.setAttribute('aria-label', handle.title);
                handle.style.top = `${halfNode + portOffset(index, outputs.length)}px`;
                element.appendChild(handle);
            });

            if (this.showLabels) this.addLabels(element, node);
            this.nodeElements.set(id, element);
            this.positionNode(element, this.nodePosition(node));
            return element;
        }

        addIcon(body, node) {
            const icon = String(node.icon || '');
            if (icon.startsWith('data:image/')) {
                const image = document.createElement('img');
                image.src = icon;
                image.alt = '';
                image.draggable = false;
                body.appendChild(image);
                return;
            }
            const text = document.createElement('span');
            text.textContent = icon.replace(/[▶↩](?!\uFE0E)/g, '$&\uFE0E') || String(node.title || '?').slice(0, 2);
            text.setAttribute('aria-hidden', 'true');
            if (text.textContent.length > 2) text.className = 'ev3-diagram-icon-wide';
            body.appendChild(text);
        }

        addLabels(element, node) {
            const bottom = document.createElement('div');
            bottom.className = 'ev3-diagram-node-labels ev3-diagram-node-labels-bottom';
            bottom.classList.toggle('ev3-diagram-node-labels-code', node.kind === 'text');
            const top = document.createElement('div');
            top.className = 'ev3-diagram-node-labels ev3-diagram-node-labels-top';
            const title = document.createElement('b');
            title.className = 'ev3-diagram-node-title';
            title.textContent = node.title || '';
            bottom.appendChild(title);

            for (const value of node.labels || []) {
                const typed = value && typeof value === 'object';
                const editable = typed && typeof value.key === 'string';
                const label = document.createElement(editable ? 'button' : 'span');
                if (editable) {
                    label.type = 'button';
                    label.className = 'ev3-diagram-parameter-label';
                    label.dataset.labelKey = value.key;
                    label.title = 'Двойной щелчок — изменить';
                    const text = document.createElement('span');
                    text.textContent = value.text ?? '';
                    label.appendChild(text);
                } else {
                    label.textContent = typed ? value.text ?? '' : value;
                }
                (typed && value.position === 'top' ? top : bottom).appendChild(label);
            }
            if (top.childElementCount) element.appendChild(top);
            element.appendChild(bottom);
        }

        isSelected(type, id) {
            id = String(id);
            if (type === 'node' && this.gesture?.kind === 'box' && this.gesture.moved) {
                return this.gesture.nodeIds.includes(id);
            }
            if (this.selection?.type === 'nodes') return type === 'node' && this.selection.ids.includes(id);
            if (this.selection?.type === 'bend') return type === 'edge' && String(this.selection.id) === id;
            return this.selection?.type === type && String(this.selection.id) === id;
        }

        isBendSelected(edge, index) {
            return this.selection?.type === 'bend' && String(this.selection.id) === edge && this.selection.index === index;
        }

        select(type, id, index) {
            this.selection = type ? { type, id } : null;
            if (type === 'bend') this.selection.index = index;
            this.emit('onSelect', this.selection);
            this.syncSelection();
        }

        selectNodes(ids) {
            this.selection = ids.length === 1 ? { type: 'node', id: ids[0] }
                : ids.length > 1 ? { type: 'nodes', ids } : null;
            if (this.handlers.onSelectNodes) this.emit('onSelectNodes', ids);
            else this.emit('onSelect', this.selection);
            this.syncSelection();
        }

        syncSelection() {
            for (const [id, element] of this.nodeElements) {
                element.classList.toggle('is-selected', this.isSelected('node', id));
            }
            for (const element of this.wires.children) {
                const id = element.dataset.edgeId;
                const isSelected = this.isSelected('edge', id);
                if (isSelected || element.classList.contains('is-selected')) {
                    for (const handle of element.querySelectorAll('[data-bend-index]')) {
                        handle.classList.toggle('is-selected', this.isBendSelected(id, Number(handle.dataset.bendIndex)));
                    }
                }
                element.classList.toggle('is-selected', isSelected);
            }
        }

        nodePosition(node) {
            const gesture = this.gesture;
            if (gesture?.kind === 'move' && gesture.origins.has(String(node.id))) {
                const origin = gesture.origins.get(String(node.id));
                return point(origin.x + gesture.delta.x, origin.y + gesture.delta.y);
            }
            return point(Number(node.x) || 0, Number(node.y) || 0);
        }

        positionNode(element, position) {
            element.style.transform = `translate(${position.x}px, ${position.y}px)`;
        }

        outputGeometry(node, key) {
            const outputs = outputsFor(node);
            const found = outputs.findIndex(output => String(output.id) === String(key));
            const index = Math.max(0, found);
            const offset = portOffset(index, outputs.length);
            const centered = ['if', 'while'].includes(node.kind);
            return { offset, output: outputs[index], centered };
        }

        connectionBends(a, b) {
            if (!this.snapToGrid || a.x === b.x || a.y === b.y) return [];
            const horizontal = Math.abs(b.x - a.x) >= Math.abs(b.y - a.y);
            const midpoint = (u, v) => Math.round((u + v) / (2 * cell)) * cell;
            if (horizontal) {
                const x = midpoint(a.x, b.x);
                return x === a.x || x === b.x ? [point(b.x,a.y)] : [point(x,a.y), point(x,b.y)];
            }
            const y = midpoint(a.y, b.y);
            return y === a.y || y === b.y ? [point(a.x,b.y)] : [point(a.x,y), point(b.x,y)];
        }

        bendsFor(edge) {
            const gesture = this.gesture;
            if (gesture?.kind === 'bend' && gesture.moved && gesture.edge === String(edge.id)) {
                return gesture.previewBends;
            }
            const bends = edge.bends || [];
            if (gesture?.kind === 'move' && gesture.origins.has(String(edge.from)) && gesture.origins.has(String(edge.to))) {
                return bends.map(bend => point(bend.x + gesture.delta.x, bend.y + gesture.delta.y));
            }
            // Recompute only the exact automatic elbows on a single-end move.
            // Retain every hand-placed bend, including explicit detours.
            if (gesture?.kind === 'move' && this.snapToGrid && bends.length &&
                (gesture.origins.has(String(edge.from)) || gesture.origins.has(String(edge.to)))) {
                const from=this.nodes.get(String(edge.from)), to=this.nodes.get(String(edge.to));
                if (from && to) {
                    const old=this.connectionBends(centerOf(from),centerOf(to));
                    if (old.length===bends.length && old.every((v,i)=>distance(v,bends[i])<.01)) {
                        const a=centerOf(this.nodePosition(from)), b=centerOf(this.nodePosition(to));
                        if ((a.x===b.x || a.y===b.y) && !this.obstructed(a,b,from,to)) return [];
                    }
                }
            }
            return bends;
        }

        obstructed(a,b,from,to) {
            for (const n of this.nodes.values()) {
                if(n===from || n===to)continue;
                const c=centerOf(this.nodePosition(n));
                if (Math.abs(c.x-(a.x+b.x)/2) < Math.abs(a.x-b.x)/2+halfNode &&
                    Math.abs(c.y-(a.y+b.y)/2) < Math.abs(a.y-b.y)/2+halfNode) return true;
            }
            return false;
        }

        wireGeometry(edge, from, to, port = this.outputGeometry(from, edge.output)) {
            const a = this.nodePosition(from);
            const b = this.nodePosition(to);
            const origin = centerOf(a);
            const target = centerOf(b);
            let bends = this.bendsFor(edge);
            if (!bends.length && distance(origin, target) < .1) {
                bends = [point(a.x + nodeSize + cell, origin.y), point(a.x + nodeSize + cell, a.y - cell), point(origin.x, a.y - cell)];
            }

            const first = bends[0] || target;
            const last = bends[bends.length - 1];
            if (port.centered) {
                const start = facingEdgeCenter(origin, first);
                const end = facingEdgeCenter(target, last || origin);
                return { points: [start, ...bends, end], bends };
            }
            const dx = first.x - origin.x;
            const dy = first.y - origin.y;
            const length = Math.hypot(dx, dy) || 1;
            const startOrigin = point(origin.x - dy * port.offset / length, origin.y + dx * port.offset / length);
            const start = borderPoint(a, startOrigin, first);
            const end = borderPoint(b, target, last || startOrigin);
            return { points: [start, ...bends, end], bends };
        }

        spaceLoopArrows(lanes) {
            // Offset coincident endpoints on the same side of a loop, in view
            // coordinates only. Do not write geometry back into the project.
            const shifted=new Set();
            for(const group of lanes.values()){
                if(group.length<2)continue;
                group.forEach(({geom,axis,atStart},i)=>{
                    if(shifted.has(geom) && geom.points.length===2)return;
                    const delta=(i-(group.length-1)/2)*Math.min(14,32/(group.length-1));
                    const pts=geom.points.slice();
                    const offset=j=>{pts[j]={...pts[j],[axis]:pts[j][axis]+delta};};
                    offset(atStart?0:pts.length-1);
                    offset(atStart?1:pts.length-2);
                    geom.points=pts;
                    shifted.add(geom);
                });
            }
        }

        drawWires() {
            this.wires.textContent = '';
            const wires = document.createDocumentFragment();
            this.wirePaths.clear();
            const routes=new Map(), lanes=new Map();
            for(const edge of this.edges) {
                const from=this.nodes.get(String(edge.from)),to=this.nodes.get(String(edge.to));
                if(!from||!to)continue;
                const geom=this.wireGeometry(edge,from,to);
                routes.set(edge,geom);
                if(from.kind!=='while' && to.kind!=='while')continue;
                const pts=geom.points;
                for(const atStart of [true,false]){
                    const node=atStart?from:to;
                    if(node.kind!=='while')continue;
                    const end=atStart?pts[0]:pts.at(-1), near=atStart?pts[1]:pts.at(-2);
                    if(distance(end,near)<1)continue;
                    const axis=end.x===near.x?'x':end.y===near.y?'y':null;
                    if(!axis)continue;
                    const key=[node.id,end.x,end.y,axis].join(':');
                    if(!lanes.has(key))lanes.set(key,[]);
                    lanes.get(key).push({geom,axis,atStart});
                }
            }
            this.spaceLoopArrows(lanes);
            for (const edge of this.edges) {
                const from = this.nodes.get(String(edge.from));
                const to = this.nodes.get(String(edge.to));
                if (!from || !to) continue;

                const id = String(edge.id);
                const group = svgElement('g', { 'data-edge-id': id, class: 'ev3-diagram-wire' });
                group.classList.toggle('is-selected', this.isSelected('edge', id));
                group.classList.toggle('is-invalid', Boolean(edge.error) || containsError(this.edgeErrors, id));
                group.classList.toggle('is-drop-target', this.dropEdge === id);
                const port = this.outputGeometry(from, edge.output);
                const geometry = routes.get(edge);
                const { points, bends } = geometry;
                this.wirePaths.set(id, { ...geometry, from: String(edge.from), to: String(edge.to) });

                const path = pathData(points);
                group.append(
                    svgElement('path', { d: path, class: 'ev3-diagram-wire-hit' }),
                    svgElement('path', { d: path, class: 'ev3-diagram-wire-line' }),
                    svgElement('path', { d: arrowData(points), class: 'ev3-diagram-wire-line' })
                );
                const label = edge.label === undefined ? port.output.label : edge.label;
                if (label && this.showLabels) {
                    const centered = from.kind === 'if' && ['yes', 'no'].includes(edge.output);
                    const nodeLabels = this.nodeElements.get(String(from.id)).querySelector('.ev3-diagram-node-labels-bottom');
                    const position = centered ? midpoint(points)
                        : points[1].y > points[0].y && nodeLabels
                            ? downwardLabelPosition(points, this.nodePosition(from), nodeLabels) : labelPosition(points);
                    const text = svgElement('text', {
                        x: position.x, y: position.y - (centered ? 7 : 0), 'text-anchor': centered ? 'middle' : 'start',
                        class: 'ev3-diagram-wire-label', tabindex: '0', role: 'button',
                        'aria-label': `Выбрать стрелку «${label}»`
                    });
                    text.textContent = label;
                    group.appendChild(text);
                }
                bends.forEach((bend, index) => {
                    const handle = svgElement('circle', {
                        class: 'ev3-diagram-bend-handle', 'data-bend-index': index, cx: bend.x, cy: bend.y, r: bendRadius
                    });
                    handle.classList.toggle('is-selected', this.isBendSelected(id, index));
                    group.appendChild(handle);
                });
                for (const endpoint of [points[0], points.at(-1)]) {
                    group.appendChild(svgElement('circle', {
                        class: 'ev3-diagram-endpoint-handle', cx: endpoint.x, cy: endpoint.y, r: 4.5
                    }));
                }
                wires.appendChild(group);
            }
            this.wires.appendChild(wires);
        }

        screenToWorld(clientX, clientY) {
            const frame = this.root.getBoundingClientRect();
            return point((clientX - frame.left - this.view.x) / this.view.scale,
                (clientY - frame.top - this.view.y) / this.view.scale);
        }

        snapPoint(position) {
            if (!this.snapToGrid) return point(Math.round(position.x), Math.round(position.y));
            return point(Math.round(position.x / cell) * cell, Math.round(position.y / cell) * cell);
        }

        pastePosition() {
            if (!this.pointerPosition) return null;
            const { x, y } = this.pointerPosition;
            const frame = this.root.getBoundingClientRect();
            if (x < frame.left || x >= frame.right || y < frame.top || y >= frame.bottom) return null;
            return this.snapPoint(topLeftOf(this.screenToWorld(x, y)));
        }

        capture(event, gesture) {
            this.gesture = { ...gesture, pointer: event.pointerId, start: point(event.clientX, event.clientY) };
            this.root.setPointerCapture(event.pointerId);
        }

        pointerDown(event) {
            if (event.button === 2) this.rightDownOnNode = !!event.target.closest('[data-node-id]');
            if (this.gesture || event.isPrimary === false || (event.button !== 2 && event.target.closest('[data-label-key]'))) return;
            this.root.focus({ preventScroll: true });

            const element = event.target.closest('[data-node-id]');
            const edge = event.target.closest('[data-edge-id]');
            const node = element && this.nodes.get(element.dataset.nodeId);
            const output = event.target.closest('[data-output-id]');
            const origin = this.screenToWorld(event.clientX, event.clientY);
            const endpoint = event.button === 0 && !this.spaceHeld && !output
                ? this.endpointAt(origin, edge?.dataset.edgeId, node?.id) : null;

            if (event.button === 1 || (event.button === 0 && this.spaceHeld)) {
                this.capture(event, { kind: 'pan', x: this.view.x, y: this.view.y });
                this.root.classList.add('is-panning');
            } else if (node && (event.button === 2 || (event.button === 0 && output))) {
                this.startConnection(event, node, output);
            } else if (endpoint) {
                this.select('edge', endpoint.edge.id);
                this.capture(event, { kind: 'reconnect', ...endpoint });
                this.root.classList.add('is-connecting');
            } else if (event.button === 0 && node) {
                this.startMove(event, node);
            } else if (event.button === 0) {
                const edgeId = edge?.dataset.edgeId;
                const bend = this.bendAt(origin, edgeId);
                if (bend || edgeId) this.startBend(event, bend?.edge || edgeId, origin, bend?.index);
                else this.capture(event, { kind: 'box', origin, nodeIds: [] });
            } else {
                return;
            }
            event.preventDefault();
        }

        startConnection(event, node, handle) {
            const position = this.nodePosition(node);
            const cursor = this.screenToWorld(event.clientX, event.clientY);
            const splitBody = !handle && (node.kind === 'if' || node.kind === 'while')
                && event.target.closest('.ev3-diagram-node-body');
            const outputs = outputsFor(node);
            const outputIndex = splitBody && cursor.y >= position.y + halfNode ? 1 : 0;
            const output = handle ? handle.dataset.outputId : (outputs[outputIndex] || outputs[0]).id;
            const from = handle
                ? point(position.x + nodeSize + 8, position.y + halfNode + this.outputGeometry(node, output).offset)
                : splitBody ? cursor : centerOf(position);
            if (!(event.button === 2 && this.selection?.type === 'nodes' && this.isSelected('node', String(node.id))))
                this.select('node', node.id);
            this.capture(event, { kind: handle ? 'arrow' : 'stroke', node: node.id, output, from });
            this.root.classList.add('is-connecting');
        }

        startMove(event, node) {
            const id = String(node.id);
            const preserveGroup = this.selection?.type === 'nodes' && this.isSelected('node', id);
            const group = preserveGroup ? this.selection.ids : [id];
            if (!preserveGroup) this.select('node', id);
            const origins = new Map(group.filter(key => this.nodes.has(key)).map(key => [key, this.nodePosition(this.nodes.get(key))]));
            this.capture(event, { kind: 'move', node: id, origins, delta: point(0, 0) });
        }

        endpointAt(cursor, hitEdge, nodeId) {
            const tolerance = 11 / this.view.scale;
            let nearest = null;
            for (const edge of this.edges) {
                const id = String(edge.id);
                const route = this.wirePaths.get(id);
                if (!route || (nodeId && id !== hitEdge && !this.isSelected('edge', id))) continue;
                for (const [side, endpoint] of [['from', route.points[0]], ['to', route.points.at(-1)]]) {
                    if (nodeId && String(edge[side]) !== String(nodeId)) continue;
                    const gap = distance(cursor, endpoint);
                    if (gap <= tolerance && (!nearest || gap < nearest.gap)) nearest = { edge, route, side, gap };
                }
            }
            return nearest;
        }

        bendAt(cursor, edge) {
            const selectedEdge = ['edge', 'bend'].includes(this.selection?.type) ? String(this.selection.id) : null;
            const tolerance = Math.max(bendHitRadius / this.view.scale, bendRadius + 1 / this.view.scale);
            let nearest = null;
            for (const id of new Set([selectedEdge, edge])) {
                this.wirePaths.get(id)?.bends.forEach((bend, index) => {
                    const gap = distance(cursor, bend);
                    if (gap <= tolerance && (!nearest || gap < nearest.gap)) nearest = { edge: id, index, gap };
                });
            }
            return nearest;
        }

        startBend(event, edge, cursor, index) {
            const hitLine = event.target.closest('.ev3-diagram-wire-hit');
            const route = this.wirePaths.get(edge);
            if (!route) return;
            const bends = [...route.bends];
            if (index !== undefined) {
                this.select('bend', edge, index);
                this.capture(event, { kind: 'bend', edge, bends, index, origin: bends[index] });
                return;
            }
            this.select('edge', edge);
            if (!hitLine) return;
            const hit = closestSegment(route.points, cursor);
            if (!hit) return;
            bends.splice(hit.index, 0, hit.point);
            this.capture(event, { kind: 'bend', edge, bends, index: hit.index, origin: hit.point });
        }

        connectionTarget(clientX, clientY) {
            const hit = document.elementFromPoint(clientX, clientY);
            const element = hit && hit.closest('[data-node-id]');
            if (!element || !this.root.contains(element)) return null;
            return this.nodes.get(element.dataset.nodeId) || null;
        }

        pointerMove(event) {
            this.pointerPosition = point(event.clientX, event.clientY);
            const worldPoint = this.screenToWorld(event.clientX, event.clientY);
            this.emit('onPointerPosition', Math.round(worldPoint.x), Math.round(worldPoint.y));
            const gesture = this.gesture;
            if (!gesture || gesture.pointer !== event.pointerId) return;

            const dx = event.clientX - gesture.start.x;
            const dy = event.clientY - gesture.start.y;
            gesture.moved = gesture.moved || Math.hypot(dx, dy) > 4;
            if (!gesture.moved) return;

            if (gesture.kind === 'move') {
                const origin = gesture.origins.get(gesture.node);
                const proposed = point(origin.x + dx / this.view.scale, origin.y + dy / this.view.scale);
                const target = this.movePlacement(event, gesture, proposed, worldPoint);
                gesture.delta = point(target.x - origin.x, target.y - origin.y);
                this.updateMovedNodes(gesture.origins.keys(), true);
                this.highlightDropEdge(gesture.split?.edgeId || null);
            } else if (gesture.kind === 'pan') {
                this.view.x = gesture.x + dx;
                this.view.y = gesture.y + dy;
                this.applyView();
            } else if (gesture.kind === 'box') {
                this.updateBoxSelection(gesture, worldPoint, event);
            } else if (gesture.kind === 'bend') {
                gesture.previewBends = [...gesture.bends];
                gesture.previewBends[gesture.index] = this.draggedPoint(gesture.origin, dx, dy);
                this.drawWires();
            } else {
                this.updateConnection(event, gesture, worldPoint);
            }
        }

        draggedPoint(origin, dx, dy) {
            return this.snapPoint(point(origin.x + dx / this.view.scale, origin.y + dy / this.view.scale));
        }

        movePlacement(event, gesture, proposed, cursor) {
            const frame = this.root.getBoundingClientRect();
            const onCanvas = event.clientX >= frame.left && event.clientX < frame.right
                && event.clientY >= frame.top && event.clientY < frame.bottom;
            if (gesture.origins.size === 1 && onCanvas) {
                gesture.split = this.edgeAt(centerOf(proposed), gesture.node) || this.edgeAt(cursor, gesture.node);
            } else {
                gesture.split = null;
            }
            return this.snapPoint(gesture.split ? topLeftOf(gesture.split.point) : proposed);
        }

        updateMovedNodes(ids, moving = false) {
            for (const id of ids) {
                const element = this.nodeElements.get(id);
                const node = this.nodes.get(id);
                if (element && node) {
                    this.positionNode(element, this.nodePosition(node));
                    element.classList.toggle('is-moving', moving);
                }
            }
            this.drawWires();
        }

        updateBoxSelection(gesture, cursor, event) {
            const frame = this.root.getBoundingClientRect();
            const rectangle = bounds(gesture.start, point(event.clientX, event.clientY));
            Object.assign(this.selectionBox.style, {
                left: `${rectangle.left - frame.left}px`, top: `${rectangle.top - frame.top}px`,
                width: `${rectangle.right - rectangle.left}px`, height: `${rectangle.bottom - rectangle.top}px`
            });
            this.selectionBox.hidden = false;

            const chosen = bounds(gesture.origin, cursor);
            gesture.nodeIds = [];
            for (const [id, node] of this.nodes) {
                const pos = this.nodePosition(node);
                if (pos.x <= chosen.right && pos.x + nodeSize >= chosen.left
                    && pos.y <= chosen.bottom && pos.y + nodeSize >= chosen.top) {
                    gesture.nodeIds.push(id);
                }
            }
            this.syncSelection();
        }

        updateConnection(event, gesture, destination) {
            const target = this.connectionTarget(event.clientX, event.clientY);
            const targetId = target && String(target.id);
            for (const [id, element] of this.nodeElements) {
                element.classList.toggle('is-drop-target', id === targetId);
            }

            if (gesture.kind === 'reconnect') {
                const points = [...gesture.route.points];
                const index = gesture.side === 'from' ? 0 : points.length - 1;
                const neighbor = points[index === 0 ? 1 : index - 1];
                const position = target && this.nodePosition(target);
                points[index] = position ? borderPoint(position, centerOf(position), neighbor) : destination;
                this.preview.setAttribute('d', pathData(points));
                this.preview.removeAttribute('display');
                this.preview.classList.remove('is-sketch');
                this.previewArrow.setAttribute('d', arrowData(points));
                this.previewArrow.removeAttribute('display');
                return;
            }

            const from = this.nodes.get(String(gesture.node));
            if (!from) return;
            const port = this.outputGeometry(from, gesture.output);
            const end = this.snapToGrid ? this.snapPoint(destination) : destination;
            const current = target ? this.wireGeometry({}, from, target, port).points
                : [port.centered ? facingEdgeCenter(centerOf(this.nodePosition(from)), end) : gesture.from, end];
            this.preview.setAttribute('d', pathData(current));
            this.preview.removeAttribute('display');
            this.preview.classList.toggle('is-sketch', gesture.kind === 'stroke');
            if (gesture.kind === 'arrow') {
                this.previewArrow.setAttribute('d', arrowData(current));
                this.previewArrow.removeAttribute('display');
            }
        }

        pointerUp(event) {
            const gesture = this.gesture;
            if (!gesture || gesture.pointer !== event.pointerId) return;
            this.pointerMove(event);
            if (gesture.kind === 'move') {
                this.finishMove(gesture, event);
                return;
            }
            this.clearGesture(gesture);
            if (gesture.kind === 'box') {
                this.selectNodes(gesture.nodeIds);
            } else if (gesture.kind === 'bend' && gesture.moved) {
                this.emit('onBendEdge', gesture.edge, gesture.previewBends, gesture.index);
            } else if (gesture.kind === 'reconnect' && gesture.moved) {
                const target = this.connectionTarget(event.clientX, event.clientY);
                const frame = this.root.getBoundingClientRect();
                if (!target && (event.clientX < frame.left || event.clientX >= frame.right ||
                        event.clientY < frame.top || event.clientY >= frame.bottom)) return;
                const outputs = target && gesture.side === 'from' ? outputsFor(target) : [];
                const output = outputs.find(port => port.id === gesture.edge.output) || outputs[0];
                this.emit('onReconnectEdge', String(gesture.edge.id), gesture.side, target ? String(target.id) : null, output?.id);
            } else if ((gesture.kind === 'arrow' || gesture.kind === 'stroke') && gesture.moved) {
                const target = this.connectionTarget(event.clientX, event.clientY);
                const source = this.nodes.get(String(gesture.node));
                if (target && source) {
                    const bends = this.connectionBends(centerOf(this.nodePosition(source)), centerOf(this.nodePosition(target)));
                    this.emit('onConnect', gesture.node, target.id, gesture.output, bends);
                }
            } else if (gesture.kind === 'stroke' && event.button === 2) {
                this.emit('onNodeContextMenu', gesture.node, event, this.nodeElements.get(String(gesture.node)));
            }
        }

        finishMove(gesture, event) {
            const moved = gesture.delta.x !== 0 || gesture.delta.y !== 0;
            const nodes = [...gesture.origins.keys()].filter(id => this.nodes.has(id))
                .map(id => ({ id, ...this.nodePosition(this.nodes.get(id)) }));
            const changedEdges = this.edges.filter(edge => edge.bends?.length
                && ((gesture.origins.has(String(edge.from)) && gesture.origins.has(String(edge.to)))
                    || this.bendsFor(edge).length!==edge.bends.length));
            const bends = changedEdges.map(edge => ({ id: String(edge.id), bends: this.bendsFor(edge) }));
            this.clearGesture(gesture);
            for (const id of gesture.origins.keys()) this.nodeElements.get(id)?.classList.remove('is-moving');
            this.highlightDropEdge(null);

            if (!gesture.moved) {
                if (this.selection?.type === 'nodes') this.select('node', gesture.node);
                this.recordNodeClick(event, gesture.node);
                return;
            }
            this.lastNodeClick = null;
            if ((!moved && !gesture.split) || !nodes.length) return;
            if (nodes.length === 1 && this.handlers.onMoveNode && (gesture.split || !bends.length)) {
                this.emit('onMoveNode', nodes[0].id, nodes[0].x, nodes[0].y, splitDetails(gesture.split), bends);
            } else {
                this.emit('onMoveNodes', nodes, bends);
            }
        }

        clearGesture(gesture) {
            this.gesture = null;
            if (this.root.hasPointerCapture(gesture.pointer)) this.root.releasePointerCapture(gesture.pointer);
            this.root.classList.remove('is-connecting', 'is-panning');
            this.selectionBox.hidden = true;
            this.preview.setAttribute('display', 'none');
            this.previewArrow.setAttribute('display', 'none');
            for (const element of this.nodeElements.values()) element.classList.remove('is-drop-target');
        }

        cancelGesture(event) {
            const gesture = this.gesture;
            if (!gesture || (event && gesture.pointer !== event.pointerId)) return;
            this.clearGesture(gesture);
            if (gesture.kind === 'move') {
                this.highlightDropEdge(null);
                this.updateMovedNodes(gesture.origins.keys());
            } else if (gesture.kind === 'bend') {
                this.drawWires();
            } else if (gesture.kind === 'box') {
                this.syncSelection();
            }
        }

        recordNodeClick(event, node) {
            const now = { node, at: event.timeStamp, position: point(event.clientX, event.clientY) };
            const last = this.lastNodeClick;
            const touch=event.pointerType==='touch';
            if (last && last.node === node && now.at - last.at <= 450 && distance(now.position, last.position) <= (touch ? 18 : 7)) {
                this.lastNodeClick = null;
                this.emit('onEditNode', node);
            } else {
                this.lastNodeClick = now;
            }
        }

        editLabel(event) {
            const label = event.target.closest('button[data-label-key]');
            const node = label?.closest('[data-node-id]');
            if (!node) return;
            event.preventDefault();
            event.stopPropagation();
            this.emit('onEditLabel', node.dataset.nodeId, label.dataset.labelKey);
        }

        parameterLabel(id, key) {
            return this.nodeElements.get(String(id))?.querySelector(`button[data-label-key="${CSS.escape(key)}"]`);
        }

        setPaletteDragPreview(data) {
            this.paletteDrag = data;
            this.palettePreview.hidden = true;
            this.palettePreview.replaceChildren();
            this.highlightDropEdge(null);
            if (!data) return;
            const body = document.createElement('div');
            body.className = 'ev3-diagram-node-body';
            this.addIcon(body, data);
            this.palettePreview.appendChild(body);
            this.palettePreview.style.setProperty('--diagram-node-fill', data.color || '#17675d');
        }

        dragOver(event) {
            const transfer = event.dataTransfer;
            if (!transfer) return;
            const types = Array.from(transfer.types || []);
            if (!this.paletteDrag?.id && !types.includes(commandMime) && !types.includes('text/plain')) return;
            event.preventDefault();
            transfer.dropEffect = 'copy';
            const cursor = this.screenToWorld(event.clientX, event.clientY);
            const candidate = this.edgeAt(cursor);
            this.highlightDropEdge(candidate && candidate.edgeId);
            if (this.paletteDrag) {
                this.positionNode(this.palettePreview, this.snapPoint(topLeftOf(candidate?.point || cursor)));
                this.palettePreview.hidden = false;
            }
        }

        edgeAt(cursor, excludedNode = null) {
            for (const [id, node] of this.nodes) {
                if (id === excludedNode) continue;
                const { x, y } = this.nodePosition(node);
                if (cursor.x > x && cursor.x < x + nodeSize && cursor.y > y && cursor.y < y + nodeSize) return null;
            }
            const tolerance = 16 / this.view.scale;
            let nearest = null;
            for (const [edgeId, route] of this.wirePaths) {
                if (route.from === excludedNode || route.to === excludedNode) continue;
                const closest = closestSegment(route.points, cursor);
                if (closest && closest.gap <= tolerance && (!nearest || closest.gap <= nearest.gap)) {
                    nearest = { edgeId, ...closest, bends: route.bends };
                }
            }
            return nearest;
        }

        highlightDropEdge(id) {
            if (id === this.dropEdge) return;
            this.dropEdge = id;
            for (const wire of this.wires.children) {
                wire.classList.toggle('is-drop-target', wire.dataset.edgeId === id);
            }
        }

        drop(event) {
            const transfer = event.dataTransfer;
            if (!transfer) return;
            const id = this.paletteDrag?.id || transfer.getData(commandMime) || transfer.getData('text/plain');
            if (!id) return;
            event.preventDefault();
            this.root.focus({ preventScroll: true });
            const cursor = this.screenToWorld(event.clientX, event.clientY);
            const candidate = this.edgeAt(cursor);
            const position = this.snapPoint(topLeftOf(candidate?.point || cursor));
            this.setPaletteDragPreview(null);
            this.emit('onDropCommand', id, position.x, position.y, splitDetails(candidate));
        }

        keyDown(event) {
            const label = event.target.closest('[data-label-key]');
            if (label) {
                if (event.key === 'Enter' || event.code === 'Space') this.editLabel(event);
                if (event.key === 'Delete' || event.key === 'Backspace') event.stopPropagation();
                return;
            }
            const wireLabel = event.target.closest('.ev3-diagram-wire-label');
            if (wireLabel && (event.key === 'Enter' || event.code === 'Space')) {
                event.preventDefault();
                this.root.focus({ preventScroll: true });
                this.select('edge', wireLabel.parentElement.dataset.edgeId);
                return;
            }
            if (event.code === 'Space') {
                event.preventDefault();
                this.setSpaceHeld(true);
            } else if (event.key === 'Escape' && this.gesture) {
                event.preventDefault();
                this.cancelGesture();
            } else if ((event.key === 'Delete' || event.key === 'Backspace') && this.selection) {
                event.preventDefault();
                event.stopPropagation();
                if (event.repeat) return;
                this.cancelGesture();
                this.emit('onDeleteSelection', this.selection);
            }
        }

        setSpaceHeld(held) {
            this.spaceHeld = held;
            this.root.classList.toggle('is-pan-ready', held);
        }

        applyView() {
            const { x, y, scale } = this.view;
            this.world.style.transform = `translate(${x}px, ${y}px) scale(${scale})`;
            this.root.style.setProperty('--diagram-grid-step', `${cell * scale}px`);
            this.root.style.setProperty('--diagram-grid-major-step', `${cell * 5 * scale}px`);
            this.root.style.setProperty('--diagram-grid-x', `${x}px`);
            this.root.style.setProperty('--diagram-grid-y', `${y}px`);
        }

        zoomAt(factor, x, y) {
            const next = Math.min(2.8, Math.max(0.3, this.view.scale * factor));
            const ratio = next / this.view.scale;
            this.view.x = x - (x - this.view.x) * ratio;
            this.view.y = y - (y - this.view.y) * ratio;
            this.view.scale = next;
            this.applyView();
        }

        wheel(event) {
            if (this.gesture || !event.deltaY || event.target.closest('[data-label-key]')) return;
            event.preventDefault();
            const frame = this.root.getBoundingClientRect();
            this.zoomAt(event.deltaY < 0 ? 1.12 : 1 / 1.12, event.clientX - frame.left, event.clientY - frame.top);
        }

        zoomIn() {
            this.zoomAt(1.2, this.root.clientWidth / 2, this.root.clientHeight / 2);
        }

        zoomOut() {
            this.zoomAt(1 / 1.2, this.root.clientWidth / 2, this.root.clientHeight / 2);
        }

        resetView() {
            this.view = { x: 0, y: 0, scale: 1 };
            this.applyView();
        }

        isNodeVisible(id) {
            const element = this.nodeElements.get(String(id));
            if (!element) return false;
            const tile = element.getBoundingClientRect();
            const frame = this.root.getBoundingClientRect();
            return tile.left >= frame.left && tile.right <= frame.right
                && tile.top >= frame.top && tile.bottom <= frame.bottom;
        }

        focusNode(id) {
            const node = this.nodes.get(String(id));
            if (!node) return;
            const center = centerOf(this.nodePosition(node));
            this.view.x = this.root.clientWidth / 2 - center.x * this.view.scale;
            this.view.y = this.root.clientHeight / 2 - center.y * this.view.scale;
            this.applyView();
        }

        fit() {
            if (!this.nodes.size) return this.resetView();
            const positions = Array.from(this.nodes.values(), node => this.nodePosition(node));
            for (const route of this.wirePaths.values()) positions.push(...route.bends);
            let left = Math.min(...positions.map(position => position.x)) - cell * 2;
            let top = Math.min(...positions.map(position => position.y)) - cell * 3;
            let right = Math.max(...positions.map(position => position.x)) + nodeSize + cell * 2;
            let bottom = Math.max(...positions.map(position => position.y)) + nodeSize + cell * 3;
            for (const element of this.nodeElements.values()) {
                for (const label of element.querySelectorAll('.ev3-diagram-node-labels')) {
                    const box = label.getBoundingClientRect();
                    if (!box.width || !box.height) continue;
                    const first = this.screenToWorld(box.left, box.top);
                    const last = this.screenToWorld(box.right, box.bottom);
                    left = Math.min(left, first.x - cell * 2);
                    top = Math.min(top, first.y - cell * 3);
                    right = Math.max(right, last.x + cell * 2);
                    bottom = Math.max(bottom, last.y + cell * 3);
                }
            }
            const scale = Math.max(0.3, Math.min(1, this.root.clientWidth / (right - left), this.root.clientHeight / (bottom - top)));
            this.view = {
                scale,
                x: (this.root.clientWidth - (right + left) * scale) / 2,
                y: (this.root.clientHeight - (bottom + top) * scale) / 2
            };
            this.applyView();
        }
    }

    if (typeof module === 'object' && module.exports) module.exports = Ev3DiagramCanvas;
    root.Ev3DiagramCanvas = Ev3DiagramCanvas;
})(typeof globalThis !== 'undefined' ? globalThis : this);
