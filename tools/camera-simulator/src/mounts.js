import { CAMERA_CARD_TYPES, VISION_MODELS, cameraPorts } from './vision-optics.js';
import { VisionCamera } from './vision.js';

function isUnit(vector) {
  return Array.isArray(vector) && vector.length === 3
    && vector.every(Number.isFinite) && Math.abs(Math.hypot(...vector) - 1) < 0.01;
}

export function mountCameras(robot) {
  robot.vision = {};
  for (const [port, device] of Object.entries(robot.devices)) {
    if (device.kind !== 'camera') continue;
    if (!Object.hasOwn(VISION_MODELS, device.cameraModel)
        || !cameraPorts(robot.options.controller, device.cameraModel).includes(+port)) {
      throw Error('Проверь модель ИИ-камеры и последовательный порт.');
    }
    const {axis, up} = device;
    if (!isUnit(axis) || !isUnit(up) || Math.abs(axis.reduce((sum, v, i) => sum + v * up[i], 0)) > 0.02) {
      throw Error('Проверь положение объектива и направление верха кадра.');
    }
    robot.vision[port] = new VisionCamera(robot, +port, device);
  }
}

const cardIdRanges = {apriltag: [0, 255], tag: [1, 10], sign: [1, 5], image: [1, 11], gesture: [1, 6]};
export function validateCameraCards(objects) {
  for (const object of objects) {
    const mark = object.vision;
    if (mark == null) continue;
    if (object.kind !== 'wall' || object.mass !== 0 || !Object.hasOwn(CAMERA_CARD_TYPES, mark.type)
        || typeof mark.flat !== 'boolean' || typeof mark.value !== 'string' || mark.value.trim() === ''
        || mark.value.length > 80 || object.size.some(value => value > 0.6) || object.motion) {
      throw Error('Некорректная карточка камеры.');
    }
    const bounds = cardIdRanges[mark.type];
    if (bounds && (!/^\d+$/.test(mark.value) || +mark.value < bounds[0] || +mark.value > bounds[1])) {
      throw Error(`ID карточки от ${bounds[0]} до ${bounds[1]}.`);
    }
  }
}
