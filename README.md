# Mombo Quest — port para Xbox 360

Port do **Mombo Quest** (jogo feito em Unity) para o Xbox 360, escrito em C++20. O projeto é **código aberto**: o
motor, os scripts do jogo e as ferramentas de conversão estão todos aqui.

O port cobre o menu, o tutorial, a vila (OPouso) e a Trilha dos Monstros até o chefe Porcossauro.

## O que tem aqui

| Pasta | Conteúdo |
|---|---|
| `game/src` | O motor (cenas, física 2D, animação, áudio, entrada, UI) e as plataformas `platform_xbox.cpp` / `platform_pc.cpp` |
| `game/src/scripts` | Os scripts do jogo portados do C# original (Mombo, inimigos, chefes, lojas, vila, menu...) |
| `game/shaders` | Os shaders dos sprites e do texto |
| `tools` | Conversores do projeto Unity para o formato do port (cenas, prefabs, texturas, textos, áudio) e o empacotador do Xbox |
| `tools/bots` | Testes automáticos: bots que jogam na versão de PC e conferem lojas, itens, bordas, totens e skins |
| `scripts` | Scripts de build (PC e Xbox) e de empacotamento |
| `data/mapdata` | Os mapas das regiões |

O resto de `data/` (cenas, texturas, áudio — uns 400 MB) **não está no repositório**: é gerado a partir do projeto
Unity original pelas ferramentas de `tools/`.

## Como gerar os dados

Precisa do projeto Unity exportado do jogo em `../Mombo Open Source/Assets Mombo Quest/ExportedProject/Assets`
(ao lado da pasta `port`) e de Python 3.

```
python3 tools/convert_scene.py --all     # cenas, prefabs e texturas -> data/scenes, data/prefabs, data/tex
python3 tools/convert_i2.py              # textos e idiomas -> data/i2.json
python3 tools/build_audio.py <vgmstream-cli> <audio_pack>   # áudio FMOD -> data/audio
```

`audio_pack` é compilado de `tools/audio_pack.cpp`; `vgmstream-cli` vem do projeto vgmstream.

## Como compilar

Em Linux ou WSL (Debian), com `cmake`, `ninja` e um compilador C++20:

```
scripts/build_pc.sh                  # versão de PC (para testes) em ~/mombo-pc
ASAN=1 scripts/build_pc.sh           # versão de PC com AddressSanitizer em ~/mombo-asan
scripts/build_xbox.sh                # mombo.xex em ~/mombo-xbox
scripts/package_xbox.sh              # pasta pronta para o console em dist/MomboQuest
```

A versão do Xbox precisa do toolchain `xsdk` em `~/xsdk` e `~/xsdk-gcc`, que **não faz parte** deste repositório.

## Testes

Com a versão ASAN compilada e os dados gerados:

```
cd tools/bots
python3 test_stores.py
python3 test_items.py
python3 test_totem.py
python3 test_skins.py
python3 test_ledges.py
```

Cada teste usa seus próprios saves e preferências e apaga tudo no fim; logs e capturas ficam em `tools/bots/out/`.

## Segredos

- No menu inicial, **Cima Cima Baixo Baixo Esquerda Direita Esquerda Direita B A** desbloqueia a skin do Mombo de
  Coroa para o perfil conectado. A troca de skin é no totem da vila.
