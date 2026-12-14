(function (root) {
    'use strict';

    const color = [114, 87, 62];
    const reflectance = (0.2126 * color[0] + 0.7152 * color[1] + 0.0722 * color[2]) / 255 * 100;
    const clampUnit = value => Math.max(0, Math.min(1, value));

    function grain(x, z) {
        let hash = Math.imul(x, 0x9e3779b1) ^ Math.imul(z, 0x85ebca77);
        hash ^= hash >>> 16;
        hash = Math.imul(hash, 0x7feb352d);
        hash ^= hash >>> 15;
        return (hash & 0xffff) / 65535;
    }

    function dirtNoise(x, z, spacing) {
        const u = x / spacing, v = z / spacing;
        const left = Math.floor(u), top = Math.floor(v);
        const smooth = t => t * t * (3 - 2 * t);
        const dx = smooth(u - left), dz = smooth(v - top);
        const row = y => grain(left, y) * (1 - dx) + grain(left + 1, y) * dx;
        return row(top) * (1 - dz) + row(top + 1) * dz;
    }

    function build(bounds, percent, createCanvas) {
        if (!(percent > 0)) return null;
        const [originX, originZ, fieldWidth, fieldHeight] = bounds;
        const scale = Math.min(150, 512 / Math.max(fieldWidth, fieldHeight));
        const width = Math.max(1, Math.ceil(fieldWidth * scale));
        const height = Math.max(1, Math.ceil(fieldHeight * scale));
        const canvas = createCanvas();
        canvas.width = width;
        canvas.height = height;
        const context = canvas.getContext('2d');
        const image = context.createImageData(width, height);

        // The map stays fixed in polygon coordinates across renders and reloads.
        for (let z = 0; z < height; ++z) {
            const pz = (z + 0.5) * fieldHeight / height;
            for (let x = 0; x < width; ++x) {
                const px = (x + 0.5) * fieldWidth / width;
                const dust = 0.55 * dirtNoise(px, pz, 0.18) + 0.3 * dirtNoise(px, pz, 0.057) +
                    0.15 * dirtNoise(px, pz, 0.013);
                const i = (z * width + x) * 4;
                image.data[i] = color[0];
                image.data[i + 1] = color[1];
                image.data[i + 2] = color[2];
                image.data[i + 3] = Math.round(255 * clampUnit((dust - 0.2) / 0.55) * percent / 100);
            }
        }
        context.putImageData(image, 0, 0);
        return {canvas, at(x, z) {
            const column = Math.floor((x - originX) * width / fieldWidth);
            const row = Math.floor((z - originZ) * height / fieldHeight);
            return column >= 0 && column < width && row >= 0 && row < height
                ? image.data[(row * width + column) * 4 + 3] / 255 : 0;
        }};
    }

    const api = {build, reflectance};
    if (typeof module === 'object' && module.exports) module.exports = api;
    else root.RoboMostFieldDirt = api;
})(globalThis);
