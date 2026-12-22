# Primeiros passos com o Niriun

Este guia mostra como usar o celular como fonte de vídeo no OBS Studio. As interfaces foram capturadas no app Android e no OBS 32.2.2 portátil. A imagem da câmera foi substituída por um cenário fictício, e o endereço IP local foi ocultado.

**[Baixar o app Niriun para Android na Google Play](https://play.google.com/store/apps/details?id=com.niriun.app)**

## 1. Instale o plugin e o app

- **Computador:** feche o OBS e instale o plugin conforme o [guia de instalação](INSTALACAO.md). Há pacotes para Windows instalado, Windows portátil, Linux nativo e Flatpak.
- **Celular:** instale o app Niriun da Google Play pelo link acima. Para Wi-Fi, conecte o computador e o celular à mesma rede.

## 2. Prepare a câmera no celular

Abra o Niriun, toque em **Escolher destino** e selecione **OBS Studio**, em **Rede local**. Depois toque no botão vermelho **Transmitir**. Se você abrir o seletor pelo botão vermelho, escolha o mesmo destino e confira o estado do app antes de tocar de novo.

<p><img src="../assets/screenshots/android-destino.webp" width="600" alt="Seletor de destino do Niriun, com OBS Studio em Rede local."></p>
<p><img src="../assets/screenshots/android-transmitir.webp" width="260" alt="Niriun com Destino: OBS Studio e o botão vermelho Transmitir na parte inferior."></p>

**Aguardando o computador** é normal nessa etapa. O celular fica pronto para receber a conexão do plugin; escolher esse destino não começa uma transmissão pela internet.

## 3. Adicione a fonte Niriun no OBS

1. Abra o OBS e escolha a cena em que quer usar a câmera.
2. No painel **Fontes**, clique em **+**, escolha **Niriun** e clique em **Criar uma nova fonte**.

   ![Janela Adicionar fonte do OBS, com Niriun selecionado e Criar uma nova fonte à direita.](../assets/screenshots/obs-adicionar.webp)

3. Nas propriedades da fonte, selecione o celular em **Dispositivo** e clique em **Ativar**.

   ![Área Conexão das propriedades da fonte. O celular Wi-Fi está selecionado e o botão Ativar aparece abaixo da porta.](../assets/screenshots/obs-ativar.webp)

4. Confirme que o estado mudou para **Conectado** e que a imagem do celular apareceu. Clique em **OK** para fechar as propriedades.

   <img src="../assets/screenshots/obs-propriedades.webp" width="640" height="420" alt="Propriedades da fonte Niriun com a prévia da câmera, estado Conectado e botão OK.">

### Se o celular não aparecer

- **Wi-Fi:** confira se os dois dispositivos estão na mesma rede e clique em **Atualizar lista de dispositivos**.
- **IP manual:** escolha **Usar endereço IP (Wi-Fi)**, digite o IP que o app mostra em **Detalhes** e mantenha a porta padrão **4699**, salvo se ela tiver sido alterada no app.
- **USB:** habilite a depuração USB, autorize o computador e escolha o dispositivo marcado como `[USB]`. É necessário ter `adb`; o pacote Flatpak usa Wi-Fi ou IP manual.

Se a lista **Fontes** nem mostrar o tipo **Niriun**, veja [como conferir a instalação](INSTALACAO.md#conferir-se-instalou). Para outros casos, veja [Problemas comuns](PROBLEMAS.md).

## Entenda o aviso na tela do celular

Quando a fonte está no **Programa**, o celular mostra **AO VIVO** e uma borda magenta. Quando está só na **Pré-visualização** do Modo Estúdio, o indicador fica âmbar. Isso é o tally: ele diz qual câmera o OBS está usando, independentemente de o OBS estar transmitindo pela internet.

![Tela de câmera do Niriun com a borda magenta e o aviso AO VIVO; imagem da câmera ilustrativa.](../assets/screenshots/android-tally.webp)

Para ajustar vídeo, áudio, controles de câmera e tally, consulte [Configuração da fonte](CONFIGURACAO.md).
