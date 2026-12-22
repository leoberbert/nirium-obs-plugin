# Protocolo

O protocolo está documentado no repositório do app (`docs/PROTOCOL.md`). O plugin é o lado do computador:

| Sentido | Mensagem | Quando |
|---|---|---|
| celular → PC | `0x01` hello, `0x0A` tamanhos, `0x18` câmeras | ao conectar |
| PC → celular | `0x0B` START (áudio, codec, resolução, fps) | depois dos tamanhos |
| celular → PC | `0x08` vídeo, `0x07` áudio Opus | contínuo |
| PC → celular | `0x09` ACK de cada pacote de vídeo | a cada decodificação |
| PC → celular | `0x10` controles da câmera | pelas propriedades da fonte |
| PC → celular | **`0x30` tally** (estado 0/1/2 e nome da fonte) | depois do START e a cada mudança |
| PC → celular | `0x01` vazio | a cada 3 s parado (o celular derruba cliente mudo após 10 s) |
| celular → PC | **`0x31` tela ao parar** (modo 1 preto, 2 cartão offline) | uma vez, ao tocar em Parar |

O `0x30` e o `0x31` são extensões do Niriun; o app original do Iriun as ignora. Com o `0x31` o app diz ao plugin o que deixar na fonte depois de um Parar deliberado (quadro preto ou o cartão "Aguardando transmissão"), sempre em 1920×1080, com o celular de pé ou deitado; se a conexão cair, a fonte fica sem imagem como antes.

O tally vem do estado da própria fonte no OBS: *programa* = a fonte está ativa (`activate`/`deactivate`), *preview* = está visível mas não ativa (`show`/`hide`, ou seja, o preview do Modo Estúdio).

## Portas

| Porta | Uso |
|---|---|
| UDP 4698 | Beacon multicast `239.255.188.58`, enviado pelo celular |
| TCP 4697 | Sondagem de descoberta (o celular responde com o hello) |
| TCP 4699 | Conexão de vídeo, áudio, tally e controles |
