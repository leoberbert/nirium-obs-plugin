#!/usr/bin/env node
// End-to-end test of several phones and several sources against a real OBS Studio (portable copy) and
// tools/phone-sim (see e2e.js for the OBS setup).
//
//   node tools/e2e/multi-e2e.js --obs <portable OBS folder> [--out <dir>]
//
//   1. Two phones at once: a second phone is added while the first one is on air and streaming; the first must not
//      be interrupted.
//   2. One phone, two sources (the phone serves one computer at a time, like the app): a saved activated source
//      never takes the phone from another one, Activate does not take it from a source that is on air, and takes it
//      from one that is not (without the old source taking it back).
//   3. A program that is not Niriun (Iriun Webcam connects to every phone it finds) holds the phone: the Niriun
//      source takes it at once; a second Niriun client is told BUSY.

const net = require('net');
const path = require('path');
const { Obs, Sim, launchObs, makeChecker, parseArgs, sleep, waitFor } = require('./lib');

const args = parseArgs(process.argv.slice(2));
if (typeof args.obs !== 'string') {
  console.error('usage: node multi-e2e.js --obs <portable OBS folder> [--out <dir>]');
  process.exit(2);
}
const OBS_DIR = path.resolve(args.obs);
const OUT = path.resolve(typeof args.out === 'string' ? args.out : 'e2e-out');
const { check, summary } = makeChecker();

const UUID_A = 'A1'.repeat(16);
const UUID_B = 'B2'.repeat(16);
const UUID_C = 'C3'.repeat(16);

async function main() {
  const simA = new Sim(['--name', 'Phone A', '--uuid', UUID_A, '--port', '4599', '--probe-port', '4597', '--queue']);
  const simB = new Sim(['--name', 'Phone B', '--uuid', UUID_B, '--port', '4799', '--probe-port', '4797', '--queue']);
  await simA.waitEvent('listening');
  await simB.waitEvent('listening');
  const simC = new Sim(['--name', 'Phone C', '--uuid', UUID_C, '--port', '4899', '--probe-port', '4897', '--priority']);
  await simC.waitEvent('listening');

  const obsProcess = launchObs(OBS_DIR, OUT);
  const obs = new Obs(OBS_DIR);
  let exitCode = 1;
  try {
    check('OBS started and obs-websocket answers', await obs.connect(90000));
    if (!obs.ws) return;

    await obs.reset(['Live', 'Backup', 'Spare']);
    for (const sceneName of ['Live', 'Backup', 'Spare']) await obs.request('CreateScene', { sceneName });
    await obs.request('SetCurrentProgramScene', { sceneName: 'Live' });

    // A source that only lists devices, to learn the address the beacons came from.
    await obs.request('CreateInput', { sceneName: 'Spare', inputName: 'Lister', inputKind: 'niriun_source', sceneItemEnabled: true });
    const listed = await waitFor(async () => {
      const r = await obs.request('GetInputPropertiesListPropertyItems', { inputName: 'Lister', propertyName: 'device_list' });
      const a = r.propertyItems.find((i) => i.itemName.startsWith('Phone A [WiFi]'));
      const b = r.propertyItems.find((i) => i.itemName.startsWith('Phone B [WiFi]'));
      const c = r.propertyItems.find((i) => i.itemName.startsWith('Phone C [WiFi]'));
      return a && b && c ? { a, b, c } : null;
    }, 12000, 500);
    check('the three phones appear in the device list', !!listed, listed ? '' : JSON.stringify((await obs.request('GetInputPropertiesListPropertyItems', { inputName: 'Lister', propertyName: 'device_list' })).propertyItems.map((i) => i.itemName)));
    if (!listed) return;
    const ipOf = (item) => /\(([^)]+)\)/.exec(item.itemName)[1];
    const ipA = ipOf(listed.a);
    const ipB = ipOf(listed.b);
    const ipC = ipOf(listed.c);
    await obs.request('RemoveInput', { inputName: 'Lister' });

    const settingsFor = (uuid, ip, port, activated) => ({
      device_list: 'uuid:' + uuid, app_port: port, cur_dev_type: 2, cur_dev_id: uuid, cur_dev_ip: ip, cur_dev_name: 'sim', activated,
    });
    const make = (scene, name, uuid, ip, port, activated) =>
      obs.request('CreateInput', { sceneName: scene, inputName: name, inputKind: 'niriun_source', sceneItemEnabled: true, inputSettings: settingsFor(uuid, ip, port, activated) });
    const press = (name) => obs.request('PressInputPropertiesButton', { inputName: name, propertyName: 'activate' });
    const isActivated = async (name) => (await obs.request('GetInputSettings', { inputName: name })).inputSettings.activated === true;

    // ---- 1. two phones at once ------------------------------------------------------------------------------
    let mA = simA.mark();
    await make('Live', 'CamA', UUID_A, ipA, 4599, false);
    await press('CamA');
    check('first activation defaults to global audio from A', !!(await simA.waitEvent('start', (e) => e.audio, 15000, mA)));
    check('phone A gets tally = program', !!(await simA.waitEvent('tally', (e) => e.state === 'program', 8000, mA)));
    await sleep(2000);

    const acksBefore = simA.count('ack');
    const mB = simB.mark();
    await make('Live', 'CamB', UUID_B, ipB, 4799, false);
    await press('CamB');
    check('B starts with video only without replacing A', !!(await simB.waitEvent('start', (e) => !e.audio, 15000, mB)));
    check('phone B gets tally = program', !!(await simB.waitEvent('tally', (e) => e.state === 'program', 8000, mB)));
    await sleep(2500);
    check('phone A was not interrupted by adding B', simA.count('disconnected') === 0 && simA.count('ack') > acksBefore + 20,
      `${simA.count('disconnected')} disconnects, ${simA.count('ack') - acksBefore} new acks`);
    check('both pictures are not blank',
      (await obs.screenshot('CamA', path.join(OUT, 'multi-A.png'))) > 15000 && (await obs.screenshot('CamB', path.join(OUT, 'multi-B.png'))) > 15000);

    // ---- 2. one phone, two sources --------------------------------------------------------------------------
    mA = simA.mark();
    await obs.request('PressInputPropertiesButton', { inputName: 'CamA', propertyName: 'global_mic_remove' });
    if (!(await simA.waitEvent('start', (e) => !e.audio, 15000, mA))) throw new Error('A did not resume as video only');
    const disconnectionsBeforeTakeover = simA.count('disconnected');
    mA = simA.mark();
    await make('Spare', 'CamA2', UUID_A, ipA, 4599, true);
    await sleep(3500);
    check('a saved activated source does not take phone A from the one using it', !(await isActivated('CamA2')) && (await isActivated('CamA')));
    check('... and it never even queued on the phone', simA.events.slice(mA).every((e) => e.ev !== 'queued' && e.ev !== 'connected'),
      JSON.stringify(simA.events.slice(mA).map((e) => e.ev)));

    await press('CamA2');
    await sleep(2500);
    check('Activate does not take the phone from a source that is on air', !(await isActivated('CamA2')) && (await isActivated('CamA')) && simA.count('disconnected') === disconnectionsBeforeTakeover);

    // Off air: the Live scene (CamA and CamB) leaves the program; CamB must stay connected.
    await obs.request('SetCurrentProgramScene', { sceneName: 'Backup' });
    await sleep(1500);
    mA = simA.mark();
    const connectedBefore = simA.count('connected');
    await press('CamA2');
    const started = await simA.waitEvent('start', () => true, 15000, mA);
    check('Activate takes phone A from a source that is off air', !!started && (await isActivated('CamA2')) && !(await isActivated('CamA')));
    await sleep(7000);
    check('the old source does not take it back (no ping-pong)', simA.count('connected') === connectedBefore + 1 && (await isActivated('CamA2')) && !(await isActivated('CamA')),
      `${simA.count('connected') - connectedBefore} new connections`);
    check('phone B stayed connected through all of it', simB.count('disconnected') === 0);
    check('CamA2 shows a picture', (await obs.screenshot('CamA2', path.join(OUT, 'multi-A2.png'))) > 15000);

    // One global mic from A, even after cutting to a scene with only B.
    const mic = (inputName, propertyName) => obs.request('PressInputPropertiesButton', { inputName, propertyName });
    const set = (inputName, inputSettings) => obs.request('SetInputSettings', { inputName, inputSettings });
    const findGlobal = async () => (await obs.request('GetInputList')).inputs.find((i) => i.inputKind === 'niriun_global_microphone');
    await obs.request('SetCurrentProgramScene', { sceneName: 'Spare' });
    const global = (await findGlobal()).inputName;
    obs.meters.CamA2 = 0;
    obs.meters[global] = 0;
    check('A routes its audio only to the global channel',
      !!(await waitFor(() => obs.meters[global] > 0.01, 5000)) && !(obs.meters.CamA2 > 0.01));
    await set('CamA2', { deactivate_wns: true });
    const aBeforeCut = simA.count('disconnected');
    obs.meters[global] = 0;
    check('A supplies global microphone audio', !!(await waitFor(() => obs.meters[global] > 0.01, 5000)));
    const cutMark = simA.mark();
    await obs.request('SetCurrentProgramScene', { sceneName: 'Live' });
    check('A loses its Program tally when switching to B',
      !!(await simA.waitEvent('tally', (e) => e.state === 'off', 8000, cutMark)));
    obs.meters[global] = 0;
    check('A still supplies global audio without reconnecting after the cut',
      !!(await waitFor(() => obs.meters[global] > 0.01, 5000)) && simA.count('disconnected') === aBeforeCut);

    const bStart = simB.mark();
    const choices = (await obs.request('GetInputPropertiesListPropertyItems', { inputName: global, propertyName: 'camera_uuid' })).propertyItems;
    const phoneB = choices.find((i) => i.itemName === 'CamB');
    check('global mixer properties list both phones and None',
      !!phoneB && choices.some((i) => i.itemName === 'CamA2') && choices.some((i) => i.itemValue === ''));
    await set(global, { camera_uuid: phoneB.itemValue });
    check('choosing B requests its audio',
      !!(await simB.waitEvent('start', (e) => e.audio, 15000, bStart)));
    check('A stops when no longer visible or the selected mic',
      !!(await simA.waitEvent('disconnected', () => true, 5000, cutMark)));
    obs.meters[global] = 0;
    check('B supplies the same global microphone after switching',
      !!(await waitFor(() => obs.meters[global] > 0.01, 5000)));
    const muteMark = simB.mark();
    await set(global, { camera_uuid: '' });
    check('None stops requesting microphone audio and keeps the global channel',
      !!(await simB.waitEvent('start', (e) => !e.audio, 15000, muteMark)) && !!(await findGlobal()));
    await obs.request('RemoveInput', { inputName: 'CamA' });
    check('deleting another camera keeps the global channel set to None', !!(await findGlobal()));
    await set(global, { camera_uuid: phoneB.itemValue });
    const { sceneItemId } = await obs.request('GetSceneItemId', { sceneName: 'Live', sourceName: 'CamB' });
    await obs.request('RemoveSceneItem', { sceneName: 'Live', sceneItemId });
    check('deleting the selected camera removes the global microphone',
      !!(await waitFor(async () => !(await findGlobal()), 5000)));

    // ---- 3. another program holds the phone ------------------------------------------------------------------
    const iriun = net.connect(4899, ipC);
    let iriunClosed = false;
    iriun.on('close', () => (iriunClosed = true));
    iriun.on('error', () => {});
    iriun.on('data', () => {});
    check('the other program got the phone first', !!(await simC.waitEvent('connected', () => true, 5000)));
    const mC = simC.mark();
    await make('Live', 'CamC', UUID_C, ipC, 4899, false);
    await press('CamC');
    check('the Niriun source takes the phone from the other program', !!(await simC.waitEvent('takeover', () => true, 8000, mC)) && !!(await simC.waitEvent('start', () => true, 15000, mC)));
    check('the other program was hung up on', !!(await waitFor(() => iriunClosed, 3000)));
    await sleep(2500);
    check('CamC shows a picture', (await obs.screenshot('CamC', path.join(OUT, 'multi-C.png'))) > 15000);

    // A second Niriun client (another OBS) is told BUSY and hung up on; CamC keeps the phone.
    let gotBusy = false;
    const second = net.connect(4899, ipC, () => second.write(Buffer.from([8, 0, 0, 0x32, 1, 0, 0, 0])));
    second.on('error', () => {});
    second.on('data', (d) => {
      if (d.includes(Buffer.from([8, 0, 0, 0x33]))) gotBusy = true;
    });
    check('a second Niriun client is told BUSY', !!(await waitFor(() => gotBusy, 5000)));
    check('... and CamC keeps the phone', simC.count('disconnected') === 1);
    second.destroy();

    exitCode = 0;
  } catch (e) {
    check('test run completed without exception', false, e.message);
  } finally {
    obsProcess.kill();
    simA.kill();
    simB.kill();
    simC.kill();
    process.exit(summary() || exitCode);
  }
}

main();
