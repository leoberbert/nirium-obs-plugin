# Testes

| O que | Como |
|---|---|
| Protocolo (sem OBS) | `ctest` |
| Celular simulado | `node tools/phone-sim/phone-sim.js` e uma fonte com *IP do WiFi* `127.0.0.1` (precisa do `ffmpeg`) |
| Ponta a ponta com OBS | `node tools/e2e/e2e.js --obs <pasta de um OBS portátil>`: descoberta, vídeo, áudio, tally, controles, rotação, HEVC e reconexão |
| Com o app de verdade | `node tools/e2e/app-e2e.js --obs <pasta> --serial <serial do adb>` |

O simulador usa H.264/HEVC e Opus reais gerados pelo `ffmpeg`, e implementa o beacon, a porta de sondagem, os controles e a rotação. Os testes ponta a ponta controlam o OBS pelo obs-websocket (porta 4466, sem autenticação, em uma cópia portátil do OBS).
