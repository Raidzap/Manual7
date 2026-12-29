# Manual7 para Linux (Omarchy A)

Os controles manuais do tweak Manual7 em um app de câmera para o **iPhone 7 Plus com Omarchy A** (Orchard Linux). É um app separado (`m7camera`) e não altera o app Câmera do sistema. Só um dos dois pode usar a câmera por vez.

O botão **M7** abre o painel. O primeiro toque em um item o seleciona; com **PEAK** ou **LUZ** já selecionado, outro toque liga ou desliga. Fechar o painel ou sair do app devolve a câmera ao automático.

Ao arrastar o **FOCO**, o focus peaking aparece sozinho e some 1,5 s depois de soltar. O item **PEAK** o mantém sempre ligado. Ele só aparece na prévia, nunca na foto ou no vídeo.

Tocar na miniatura abre a galeria do app: deslize para passar, e use pinça ou dois toques para ampliar.

## Tocar para focar

- Tocar na imagem foca naquele ponto e ajusta a exposição em até 1 EV. Uma mudança grande na cena devolve o foco e a exposição ao automático.
- Depois do toque, arrastar para cima ou para baixo muda o brilho.
- Segurar trava foco e exposição (**AE/AF LOCK**) até o próximo toque.
- Com o painel M7 aberto, o toque ajusta só o foco, que fica manual.

O driver não aceita um ponto de foco. O app percorre as posições da lente e mede a nitidez em volta do toque, o que leva cerca de 0,7 segundo na 1× e 1,3 na 2×. Mover o iPhone durante a busca ou focar em uma superfície lisa ou muito escura pode dar resultado errado.

## Estado

| Recurso | Situação |
|---|---|
| ISO, tempo em 1/3 de stop, foco manual, WB | Testados no aparelho. O ISO aparece como ganho (`4.0×`), porque o driver não informa o ISO real |
| Focus peaking | Testado: roda na GPU, a 60 fps, com a fórmula de `m7_peaking` |
| Lentes 1×, 2× e frontal | Testadas; trocar de lente volta ao automático |
| Foto | Salva JPEG de 3024 × 4032 com a exposição manual |
| Tocar para focar, EV, AE-L, AF-L, lanterna | Testados manualmente no aparelho |
| Vídeo | Herdado do app Câmera: 640 px, 15 fps |
| RAW/DNG | O driver `t8010-isp` não oferece |
| Reframe, rastreamento, API remota e webcam | Não portados |

## Compilar e instalar

Com o iPhone acessível por SSH, no PC:

    IPHONE=usuario@endereco ./compilar.sh

A [release linux-v0.1.1](https://github.com/Raidzap/Manual7/releases/tag/linux-v0.1.1) traz o app compilado para aarch64: extraia e rode `./instalar.sh` no iPhone. Ele depende do Qt 6.12; com outra versão, compile.

Para compilar no aparelho são necessários `gcc cmake ninja qt6-base qt6-declarative qt6-shadertools`. O app é instalado em `~/.local`, sem `sudo`. `TESTES=ON` também compila e roda os testes.

Para remover:

    rm ~/.local/bin/m7camera ~/.local/share/applications/dev.manual7.camera.desktop

## Pelo terminal

Com o app aberto:

    m7camera --cmd "set gain 1024"      # 256 = 1×
    m7camera --cmd "set shutter 10000"  # microssegundos
    m7camera --cmd "set focus 100"      # 0 a 255
    m7camera --cmd "set wb 5000"
    m7camera --cmd "peak 0.08"          # -1 desliga
    m7camera --cmd "camera Telephoto"   # Rear, Telephoto, Front
    m7camera --cmd "tap torchLevel"     # como tocar no item: gain, shutter, focus, wb, ev, peak, torchLevel
    m7camera --cmd "focus 0.5 0.4"      # ponto da tela, 0 a 1; "focus 0.5 0.4 lock" trava
    m7camera --cmd "photo"
    m7camera --cmd "auto"
    m7camera --cmd "state"

## Origem e licença

Derivado de [OrchardLinux/camera](https://github.com/OrchardLinux/camera), commit `5b71d80`, sob a licença MIT em [LICENSE](LICENSE). Os controles manuais estão em `src/manual.cpp`, `src/tapfocus.cpp`, `qml/M7Panel.qml` e `shaders/nv12.frag`; a matemática vem de `../Core/M7Math.c`.

Tudo o que está nesta pasta, e também `../Core/M7Math.c` e `../Core/M7Math.h`, pode ser usado, adaptado e incorporado a outros projetos sob a mesma licença MIT, inclusive na versão oficial do Omarchy A.

*Everything in this folder, plus `../Core/M7Math.c` and `../Core/M7Math.h`, may be used, adapted and included in other projects under the same MIT license, including official Omarchy A builds.*
