# Configuração da fonte

Em **Fontes → + → Niriun**, abra as propriedades da fonte.

## Propriedades

| Opção | Para que serve |
|---|---|
| **Resolução / Taxa de quadros** | O que o celular codifica (de 640×360 a 3840×2160, 24/30/60 fps) |
| **Formato de vídeo** | H.264 (padrão) ou HEVC |
| **Matriz de cor** | Auto, Rec. 601 ou Rec. 709, se as cores parecerem erradas |
| **Usar este celular como microfone global** | Mantém o microfone deste celular ao trocar de câmera ou de cena |
| **Enviar tally ao celular** | Liga ou desliga a borda NO AR / preview |
| **Desconectar quando a fonte não estiver visível** | Economiza bateria do celular |
| **Latência ultrabaixa** | Sem buffer no OBS (padrão); desligue para saída mais suave |
| **Aceleração por hardware** | Decodifica na GPU quando possível |
| **Controles da câmera** | Câmera, zoom, lanterna, espelho, travar exposição e foco |

Qualquer mudança que afete o vídeo reconecta sozinha. Se o celular sumir, o plugin continua tentando.

## Um microfone para várias cenas

O primeiro celular que você ativa vira o **Microfone Niriun** no mixer. Os demais enviam apenas imagem. Para escolher outro celular, abra **Vídeo e áudio → Usar este celular como microfone global** nas propriedades dele. O OBS salva a escolha na coleção de cenas e precisa de uma entrada Mic/Auxiliar livre; nenhum microfone existente é substituído.

No mixer, abra **Microfone Niriun → Propriedades → Dispositivo** para escolher uma das fontes Niriun ou **Nenhum**. A escolha fica salva mesmo se o celular desconectar; o OBS não troca para outro automaticamente. O tally indica a câmera no ar, não o microfone.

## Como o celular é encontrado

| Mecanismo | O que precisa |
|---|---|
| Beacon UDP multicast (`239.255.188.58:4698`), enviado pelo celular a cada 2 s | Na primeira vez o Windows pede permissão no firewall para o OBS |
| **Atualizar lista** varre a rede /24 na porta TCP 4697 | Só conexões de saída: funciona onde o multicast é bloqueado |
| USB: `adb forward` | `adb` no PATH ou no Android SDK |
| IP manual | O endereço do celular, porta 4699 |

## Como o tally funciona

O OBS já sabe em que estado cada fonte está, e o plugin repassa isso ao celular pela mesma conexão do vídeo:

| No OBS | No celular |
|---|---|
| Fonte **no programa** (saída) | Borda magenta e `AO VIVO · nome da fonte` |
| Fonte **só no preview** (Modo Estúdio) | Borda âmbar e `PREVIEW · nome da fonte` |
| Fonte fora de uso | Sem borda |

Com a fonte no ar, o app pede **dupla confirmação** antes de parar a transmissão.

> Abrir o *Multiview* ou um projetor de uma cena também conta como "visível" e acende o preview.
