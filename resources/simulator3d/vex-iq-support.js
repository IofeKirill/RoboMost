(function (root) {
    'use strict';
    function stoppingMode(value) {
        if (value === 'hold') return 'hold';
        return value === 'coast' || value === false ? 'coast' : 'brake';
    }

    function createPadFriction() {
        const anchors = new Map();
        const contactGapSeconds = 0.05;
        const maxStretch = 0.004;
        const correction = 0.22;
        let lastStep = -1;
        return function padFriction(contact, tangent, step, dt) {
            if (step !== lastStep) {
                for (const [key, anchor] of anchors) {
                    if ((step - anchor.step) * dt > contactGapSeconds) anchors.delete(key);
                }
                lastStep = step;
            }

            const {bi, bj, si, sj, ri, ni} = contact;
            const key = si.id + ':' + sj.id;
            const anchor = anchors.get(key);
            if (anchor) {
                const separation = bj.pointToWorldFrame(anchor.localB).vsub(bi.pointToWorldFrame(anchor.localA));
                const shear = separation.vsub(ni.scale(separation.dot(ni)));
                if (shear.lengthSquared() <= maxStretch * maxStretch) {
                    anchor.step = step;
                    return correction * shear.dot(tangent) / dt;
                }
            }

            // A new contact patch forms after the rubber has slipped. Its correction
            // is used only by current friction equations, within their Coulomb limits.
            const point = bi.position.vadd(ri);
            anchors.set(key, {localA: bi.pointToLocalFrame(point), localB: bj.pointToLocalFrame(point), step});
            return 0;
        };
    }

    function call(robot, op, args) {
        if (op === "vex_time") return robot.time * 1000;
        if (op === "vex_heading") return robot.yawContinuous-(robot.vexStartHeading??0);
        if (op === "vex_imu_acceleration") {
            const axis=['x','z','y'][args[0]];
            return (robot.acceleration?.[axis]??(axis==='y'?9.81:0))/9.81;
        }
        if (op === "vex_imu_rate" || op === "vex_imu_orientation") {
            const Vec=robot.chassis.position.constructor;
            if (op==="vex_imu_rate") {
                const w=robot.chassis.vectorToLocalFrame(robot.chassis.angularVelocity);
                return [w.x,w.z,-w.y][args[0]]*180/Math.PI;
            }
            const forward=robot.chassis.vectorToWorldFrame(new Vec(1,0,0));
            const lateral=robot.chassis.vectorToWorldFrame(new Vec(0,0,1));
            const up=robot.chassis.vectorToWorldFrame(new Vec(0,1,0));
            return [Math.atan2(lateral.y,up.y),Math.asin(Math.max(-1,Math.min(1,forward.y))),
                Math.atan2(forward.z,forward.x)][args[0]]*180/Math.PI;
        }
        if (op === "vex_controller") {
            const gamepad = Array.from(root.navigator?.getGamepads?.() || []).find(pad => pad?.connected);
            const key = args[0];
            if (key === "installed") return Boolean(gamepad);
            const axis = ["axisA","axisB","axisC","axisD"].indexOf(key);
            if (axis >= 0) return Math.round((gamepad?.axes?.[axis] || 0) * (axis%2===0 ? 100 : -100));
            const buttons = {buttonEUp:12,buttonEDown:13,buttonFUp:3,buttonFDown:0,
                buttonLUp:4,buttonLDown:6,buttonRUp:5,buttonRDown:7,buttonL3:10,buttonR3:11};
            return Boolean(gamepad?.buttons?.[buttons[key]]?.pressed);
        }
        if (op==="vex_screen_clear") { robot.vexScreen=[]; return true; }
        if (op.startsWith("vex_screen_")) {
            const rows=robot.vexScreen??=[];
            rows.push({op,args});
            if (rows.length>128) rows.shift();
            return true;
        }
        if (op==="vex_play_note") {
            const [octave,note,duration]=args;
            robot.sound.tone={frequency:440*2**((12*(octave-4)+note-9)/12),until:robot.time+duration/1000};
            return true;
        }
        const port = robot.port(args[0]);
        const type = robot.options.nativeMotorTypes?.[String.fromCharCode(64 + port)];
        const connected = type ? type !== "none" :
            robot.options.ports.includes(port) || robot.articulation?.motorPorts.has(port);
        if (op === "vex_motor_installed") return !!connected;
        if (op === "vex_motor_mount_reverse") return robot.options.ports[1]===port;
        if (op === "vex_sensor_installed") return Boolean(robot.devices[port]);
        if (op === "vex_device_output") {
            if (!robot.devices[port]) throw Error("К порту "+port+" не подключено устройство.");
            ((robot.vexOutputs??={})[port]??={})[args[1]]=args[2];
            return true;
        }
        if (op === "vex_camera_snapshot") {
            if (robot.devices[port]?.kind!=="camera") throw Error("К этому порту нужна камера VEX IQ.");
            const frame=robot.vexCameraSnapshot?.(port,args[1]) ?? [];
            (robot.vexCameraFrames??={})[port]=frame;
            return args[2]?frame.length:frame;
        }
        if (op==="vex_camera_property") return robot.vexCameraFrames?.[port]?.[args[1]]?.[args[2]]??0;
        if (op === "vex_sensor") {
            const mode = args[1];
            const sensor = robot.devices[port];
            if (!sensor) throw Error("К порту " + port + " не подключён датчик.");
            if (["distance","distanceVelocity","objectSize","detected"].includes(mode) && ['sonar','laser'].includes(sensor.kind)) {
                const distance=Math.min(2000,robot.read(port,sensor.kind)*(sensor.kind==="sonar"?10:1));
                if (mode==="distance") return distance;
                if (mode==="detected") return distance<2000;
                if (mode==="objectSize") return distance>=2000?0:distance<150?3:distance<450?2:1;
                const entry=(robot.vexRange??={})[port]??={time:robot.time,distance,rate:0};
                if (robot.time>entry.time) {
                    entry.rate=(entry.distance-distance)/(robot.time-entry.time)/1000;
                    entry.time=robot.time; entry.distance=distance;
                }
                return entry.rate;
            }
            if (['light','color'].includes(sensor.kind)) {
                if (mode==="brightness") return Math.round(robot.reflectAt(port));
                if (mode==="detected") return sensor.direction==="down" || robot.reflectAt(port)>0;
                if (mode==="distance") return sensor.direction==="down"?0:100;
                if (mode==="rgb" || mode==="hue") {
                    const rgb=robot.colorRGB(port).map(Math.round);
                    if (mode==="rgb") return (rgb[0]<<16)|(rgb[1]<<8)|rgb[2];
                    const max=Math.max(...rgb),min=Math.min(...rgb),diff=max-min;
                    if (!diff) return 0;
                    const sector=max===rgb[0]?(rgb[1]-rgb[2])/diff:max===rgb[1]?2+(rgb[2]-rgb[0])/diff:4+(rgb[0]-rgb[1])/diff;
                    return (sector*60+360)%360;
                }
            }
            if (mode === "touch" && sensor.kind === "touch") return Boolean(robot.read(port, "touch"));
            if (mode === "gyro" && sensor.kind === "gyro") return robot.yawContinuous;
            if (mode === "gyroRate" && sensor.kind === "gyro") return -robot.chassis.angularVelocity.y*180/Math.PI;
            throw Error("Режим датчика VEX IQ недоступен.");
        }
        if (!connected) throw Error("К порту " + port + " не подключён мотор.");
        if (op==="vex_motor_limit") {
            (robot.vexTorque??={})[port]=Math.max(0,Math.min(100,args[1]));
            return true;
        }
        const torque=robot.vexTorque?.[port]??100;
        if (op === "vex_motor") return robot.motor(port, Math.max(-torque,Math.min(torque,args[1])));
        if (op === "vex_motor_measurement") {
            const effort=Math.abs(robot.commands[port]??0)/100;
            const current=effort*.65;
            const measurements={current,power:current*7.2,torque:effort*.18,
                temperature:25+12*effort,efficiency:effort>0?65:0};
            return measurements[args[1]];
        }
        if (op === "vex_motor_stop") {
            robot.motor(port, 0);
            const mode = stoppingMode(args[1]);
            (robot.vexMotorStops ??= {})[port] = {mode};
            if (mode === 'coast') robot.vexNeedsStep = true;
            return null;
        }
        if (op === "vex_motor_busy") return Object.hasOwn(robot.targets,port);
        if (op === "vex_encoder") return robot.encoder(port);
        if (op === "vex_motor_velocity") return robot.commands[port] * robot.options.rpm * 6 / 100;
        if (op === "vex_motor_for") {
            const travel = Number(args[2]);
            if (!Number.isFinite(travel)) throw Error("Угол мотора должен быть конечным числом.");
            robot.motor(port, Math.abs(args[1]) * Math.sign(travel));
            (robot.vexMotorStops ??= {})[port] = {mode: stoppingMode(args[3])};
            if (travel && robot.commands[port]) robot.targets[port] = robot.encoder(port) + travel;
            return null;
        }
        throw Error("Команда симуляции VEX IQ недоступна.");
    }

    function nativeCall(robot, [operation, ...raw]) {
        const args = raw.map(item => item === "true" || item === "false" ? item === "true" :
            item !== "" && Number.isFinite(Number(item)) ? Number(item) : item);
        if (operation === "time") return robot.time * 1000;
        if (operation === "vex_right_port") return robot.options.ports[1];
        if (operation === "stop_all") { robot.stop(); return true; }
        if (!operation.startsWith("vex_")) throw Error("Команда 3D-модели VEX IQ недоступна.");
        return call(robot, operation, args);
    }
    const api = {call, nativeCall, createPadFriction};
    if (typeof module === 'object' && module.exports) module.exports = api;
    else root.RoboMostVexPhysics = api;
})(globalThis);
