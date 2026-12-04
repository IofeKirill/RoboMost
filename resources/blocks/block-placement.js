(function(root) {
    'use strict';

    root.RoboMostBlockPlacement = function(workspace, Blockly) {
        const gap = 24;

        function bounds(block) {
            const {topLeft, bottomRight} = block.getBoundingRectangle();
            return {left: topLeft.x, top: topLeft.y, right: bottomRight.x, bottom: bottomRight.y};
        }

        function intersects(a, b, padding) {
            return a.left < b.right + padding && a.right + padding > b.left
                && a.top < b.bottom + padding && a.bottom + padding > b.top;
        }

        function viewport() {
            const area = workspace.getParentSvg().getBoundingClientRect();
            const matrix = workspace.getCanvas().getScreenCTM();
            if (!matrix || area.width === 0 || area.height === 0) return null;
            const toolbox = workspace.getToolbox();
            const flyout = workspace.getFlyout();
            const sidebar = (toolbox?.getWidth?.() ?? toolbox?.width ?? 0)
                + (flyout?.isVisible() ? flyout.getWidth() : 0);
            return {
                left: (area.left + (workspace.RTL ? 0 : sidebar) - matrix.e) / matrix.a,
                right: (area.right - (workspace.RTL ? sidebar : 0) - matrix.e) / matrix.a,
                top: (area.top - matrix.f) / matrix.d,
                bottom: (area.bottom - matrix.f) / matrix.d,
            };
        }

        function separate(block, padding) {
            const original = bounds(block);
            const occupied = workspace.getTopBlocks(false)
                .filter(other => other !== block && other.rendered && !other.isInsertionMarker())
                .map(bounds);
            if (!occupied.some(other => intersects(original, other, padding))) return;

            const width = original.right - original.left;
            const height = original.bottom - original.top;
            const view = viewport();
            let best;
            for (const other of occupied) {
                const right = [other.right + gap, original.top];
                const left = [other.left - width - gap, original.top];
                const candidates = [
                    workspace.RTL ? left : right,
                    workspace.RTL ? right : left,
                    [original.left, other.bottom + gap],
                    [original.left, other.top - height - gap],
                ];
                for (const [x, y] of candidates) {
                    const placed = {left: x, right: x + width, top: y, bottom: y + height};
                    if (occupied.some(other => intersects(placed, other, gap))) continue;
                    const dx = x - original.left;
                    const dy = y - original.top;
                    const overflow = view ? Math.max(0, view.left - placed.left)
                        + Math.max(0, placed.right - view.right)
                        + Math.max(0, view.top - placed.top)
                        + Math.max(0, placed.bottom - view.bottom) : 0;
                    const distance = Math.abs(dx) + Math.abs(dy);
                    if (!best || overflow < best.overflow || (overflow === best.overflow && distance < best.distance)) {
                        best = {dx, dy, overflow, distance};
                    }
                }
            }
            if (best) block.moveBy(best.dx, best.dy);
        }

        workspace.pasteBlock_ = function(xml) {
            let block;
            const grouped = !!Blockly.Events.getGroup();
            if (!grouped) Blockly.Events.setGroup(true);
            try {
                Blockly.Events.disable();
                try {
                    block = Blockly.Xml.domToBlock(xml, this);
                    Blockly.scratchBlocksUtils.changeObscuredShadowIds(block);
                    const x = parseInt(xml.getAttribute('x'), 10);
                    const y = parseInt(xml.getAttribute('y'), 10);
                    if (Number.isFinite(x) && Number.isFinite(y)) {
                        const position = block.getRelativeToSurfaceXY();
                        block.moveBy((this.RTL ? -x : x) - position.x, y - position.y);
                    }
                    separate(block, gap);
                } finally {
                    Blockly.Events.enable();
                }
                if (Blockly.Events.isEnabled() && !block.isShadow()) {
                    Blockly.Events.fire(new Blockly.Events.BlockCreate(block));
                }
                block.select();
            } finally {
                if (!grouped) Blockly.Events.setGroup(false);
            }
        };

        function duplicate(block, single) {
            if (block.workspace !== workspace || !block.rendered) return;
            const xml = Blockly.Xml.blockToDom(block);
            if (single) Blockly.Xml.deleteNext(xml);
            const position = block.getRelativeToSurfaceXY();
            xml.setAttribute('x', block.RTL ? -position.x : position.x);
            xml.setAttribute('y', position.y);
            workspace.paste(xml);
        }

        const menu = Blockly.ContextMenu;
        const duplicateStack = menu.blockDuplicateOption;
        menu.blockDuplicateOption = function(block, event) {
            const option = duplicateStack.call(this, block, event);
            if (block.workspace === workspace) option.callback = () => duplicate(block, false);
            return option;
        };
        const duplicateSingle = menu.blockDuplicateCurrentOption;
        menu.blockDuplicateCurrentOption = function(block, event) {
            const option = duplicateSingle.call(this, block, event);
            if (block.workspace === workspace) option.callback = () => duplicate(block, true);
            return option;
        };

        const connection = Blockly.RenderedConnection.prototype;
        const bumpAway = connection.bumpAwayFrom_;
        connection.bumpAwayFrom_ = function(other) {
            const source = this.getSourceBlock();
            if (source.workspace !== workspace || workspace.isDragging()) return bumpAway.call(this, other);
            const sourceRoot = source.getRootBlock();
            const moved = sourceRoot.isMovable() ? sourceRoot : other.getSourceBlock().getRootBlock();
            const before = moved.getRelativeToSurfaceXY();
            const result = bumpAway.call(this, other);
            const after = moved.getRelativeToSurfaceXY();
            if (moved.rendered && moved.getParent() === null && (before.x !== after.x || before.y !== after.y)) {
                separate(moved, 0);
            }
            return result;
        };
    };
})(globalThis);
