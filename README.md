# AmpLab 0.1

Simulador de guitarra modular para iPhone (iOS 15 ou superior, roda no iPhone 6s).
Motor de som próprio, escrito do zero:

- **Cadeia modular:** adicione, remova, reordene e ligue/desligue módulos.
- **Drives:** Overdrive, Distortion (Bass/Treble/Dist/Level), Fuzz, Clean Boost
- **Amp (pré):** 3 vozes (Americano, Britânico, Moderno), com estágios valvulados modelados e tone stack passivo calculado a partir do circuito
- **Power Amp:** Single-ended, Push-pull 6L6 / EL34 / EL84 e Transistor, com Drive, Sag, Presence e Depth
- **Caixa:** 3 caixas simuladas ou seu próprio arquivo de IR (.wav)
- **Efeitos:** Noise Gate, Compressor, EQ de 6 bandas, Chorus, Tremolo, Delay, Reverb
- **Looper** de até 60 s com overdub, **afinador** e **presets** (de fábrica e seus)

---

## Como gerar o app sem Mac (usando o GitHub)

1. Crie uma conta grátis em github.com, se ainda não tiver.
2. Crie um repositório novo (botão **New**). Se ele for **público**, o build é grátis e ilimitado. Se for privado, usa a cota mensal grátis de minutos em macOS.
3. Envie esta pasta inteira para o repositório. O jeito mais fácil sem programas extras: na página do repositório, clique em **uploading an existing file** e arraste **todo o conteúdo** desta pasta.
   - Importante: a pasta `.github` precisa ir junto. Ela fica oculta no Windows, então ative "Itens ocultos" no Explorador de Arquivos. Se o arrastar não levar essa pasta, crie o arquivo pelo site (**Add file → Create new file**), com o nome `.github/workflows/build.yml`, e cole o conteúdo do arquivo de mesmo nome.
4. Vá na aba **Actions**. O build começa sozinho a cada envio, ou você pode clicar em **Build IPA → Run workflow**. Ele leva uns 5 a 10 minutos.
5. Quando ficar verde, abra a execução e baixe o artefato **AmpLab-ipa**. É um .zip com o `AmpLab.ipa` dentro.

Se o build ficar vermelho, abra o passo que falhou, copie as últimas linhas do log e me mande, que eu corrijo.

## Como instalar no iPhone pelo Windows

**Opção A: Sideloadly (mais simples)**
1. Instale o iTunes (versão do site da Apple, não a da Microsoft Store) e o Sideloadly (sideloadly.io).
2. Ligue o iPhone no PC pelo cabo e toque em "Confiar".
3. Arraste o `AmpLab.ipa` para o Sideloadly, digite seu Apple ID e clique em **Start**.
4. No iPhone, vá em **Ajustes → Geral → VPN e Gerenciamento de Dispositivo**, toque no seu Apple ID e em **Confiar**.

**Opção B: AltStore (renova sozinho)**
Instale o AltServer no Windows (altstore.io), instale o AltStore no iPhone e abra o .ipa por ele. Com o PC ligado na mesma rede Wi-Fi, ele renova a assinatura automaticamente.

Com Apple ID gratuito, a instalação vale por **7 dias**. Depois é só reinstalar ou renovar, e seus presets continuam lá.

## Primeiro uso

1. Ligue a interface (tipo iRig) na entrada de fone do iPhone e o fone na interface.
2. Abra o app e permita o acesso ao microfone.
3. Em **Ajustes** (ícone de sliders no topo), regule o **ganho de entrada** para o medidor IN ficar entre verde e amarelo quando você toca forte.
4. Se ouvir estalos, aumente o **buffer** para 256. Para menos atraso, tente 64.
5. Toque num módulo da cadeia para editá-lo. Arraste os knobs para cima ou para a direita, e toque duas vezes para voltar ao padrão. Um toque longo no módulo mostra as opções de mover e remover.

IRs (.wav) e presets ficam em **Arquivos → No meu iPhone → AmpLab**.

## Estrutura

```
AmpLab/DSP/      motor de áudio em C++ (DSPUtil.hpp, Modules.hpp, Engine.cpp, Engine.h)
AmpLab/Audio/    entrada e saída de baixa latência (RemoteIO, Objective-C)
AmpLab/Model/    catálogo de módulos, estado do rig, presets
AmpLab/UI/       interface SwiftUI
tests/           testes do motor (rodam no build e em qualquer PC com g++/clang)
project.yml      definição do projeto (XcodeGen)
```

Teste local do motor (Linux/macOS/WSL):
`g++ -O2 -std=c++17 -IAmpLab/DSP AmpLab/DSP/Engine.cpp tests/dsp_test.cpp -o dsp_test && ./dsp_test`

## Próximos passos planejados

- Motor NAM (capturas neurais) com botão A/B e medição de CPU, para comparar com este motor
- Arrastar e soltar para reordenar a cadeia
- Afinação fina dos modelos depois dos testes no aparelho
