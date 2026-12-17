# Manual do projeto — XBSX2

Lido pelas sessoes do pipeline (planning, dev, teste, finalizacao): o motor injeta o caminho deste arquivo no prompt,
e o que os roteiros do motor (`skill/etapas/*.md`) chamam de "o manual" e o que esta aqui. Criado pelo `init` do
motor em 2026-12-17 e preenchido na instalacao (AI-assisted); versione junto com o `projeto.json`.

## Caminhos

- Arvore principal: `C:\projects\XBSX2` (fork do XBSX2 = PCSX2 portado para UWP/Xbox). Nunca editar nela de dentro de
  uma lane; o dono trabalha nela em paralelo e costuma ter codigo sem commit.
- Fluxo principal: `origin/master` (`origin` = `luistiagos/RGSPS2XBX`). `upstream` = `XboxEmulationHub/XBSX2`, so
  leitura: nunca push, nunca PR (regra do `AGENTS.md`).
- Docs de demanda: `docs/<bugs|features|manutencao>/<estado>/<id>/<id>.md`. `docs/backlog/` e plano solto, fora do
  motor.
- Scripts da raiz: `publish-xbsx2.ps1` e `build-and-upload.ps1` (publicadores), `contrato-publicacao.ps1` (tag
  `publicado/<versao>`, gerador do pipeline e problemas conhecidos do DSG), `tests/publicacao/` (testes dele).

## Leituras obrigatorias (planning Passo 1, dev Passo 1)

- `AGENTS.md` da raiz: PCSX2 e emulacao sensivel a tempo; nada de refatoracao ampla; todo commit, comentario e
  mensagem leva `(AI-assisted)`; comentario ocasional "needs proper testing" no codigo novo; nunca BIOS, jogo ou chave.
- O doc da demanda inteiro, inclusive "Hipoteses descartadas" e "Resultado do teste".
- Para codigo de UI/entrada/download do app: `pcsx2-uwp/src/main.cpp` (ciclo de vida UWP), `pcsx2/ImGui/FullscreenUI*.cpp`
  (toda a interface que o cliente ve), `pcsx2/Input/` (SDL/XInput), `pcsx2/RomDownloader.cpp` (catalogo e download).

## O app e o runtime (todas as etapas)

- O que entrega: app UWP que roda jogos de PS2 no Xbox One/Series em Modo Desenvolvedor, com catalogo e download de
  jogos embutidos. A interface e a FullscreenUI (ImGui), operada por controle.
- Pacotes: `xbsx2.msixbundle` (Release AVX2, Series), `xbsx2-one.msixbundle` (Release, One), publicados em `dist/`
  com `dist/version.json`.
- **Nao ha Xbox real para teste.** Toda prova e no Windows (pacote UWP instalado no PC, com controle fisico quando
  houver) e, depois de publicar, confirmacao com cliente. Diga sempre o risco que so o console mostraria (memoria,
  ciclo de suspensao do Xbox, controle do console).

## Planning

- Causa: abrir o codigo que o cliente roda (a versao publicada = tag `publicado/<versao>`), nao so o `master`.
  Conferir se o mesmo codigo existe no `upstream/master`; se vier do upstream, dizer no doc.
- Arquivos do plano: os `.cpp/.h` tocados; mudanca em `.vcxproj`/`.props`/`.filters` e arquivo do plano tambem
  (`.github/workflows/scripts/windows/validate-vs-filters.ps1` confere os `.filters`).
- Ignorados pelo git e necessarios ao build: `deps/` e `packages/` (copiados para a lane pelo motor).

## Dev

- Build (o `build.cmd` do `projeto.json`, provado em 2026-12-17 numa worktree limpa de `origin/master`, saida 0, gera
  `bin\pcsx2-uwpx64-avx2.exe`): MSBuild do `pcsx2-uwp\pcsx2-uwp.vcxproj`, `Release AVX2|x64`, sem assinar e sem
  empacotar. O `SolutionDir` vai com UMA barra no fim: com `\\` o `cl` recebe os caminhos de "Release AVX2" sem
  aspas e falha no `common` (medido). Primeiro build numa lane: dezenas de minutos; depois, incremental.
- Formatar so os arquivos mudados com `clang-format -i` (o `.clang-format` da raiz).
- Commit: `<Area>: <frase> (AI-assisted)`, ex.: `FullscreenUI: Save and apply controller settings reset (AI-assisted)`.
- Nao commitar `dist/`, `AppPackages/`, `bin/` nem `pcsx2-uwp/Package.appxmanifest` (o bump e do publicador).

## Teste

- Prova no Windows com pacote de identidade separada, para nao tocar no XBSX2 instalado do dono: reempacotar o build
  da lane com outro `Identity.Name` (ex.: `XBSX2.<Bug>Test`), assinar com `pcsx2-uwp\pcsx2-uwp_TemporaryKey.pfx` e
  instalar (o Modo Desenvolvedor do Windows esta desligado: pasta solta nao registra). Modelo pronto nas secoes
  "Resultado do teste" de `docs/bugs/testado/xbsx2-reset-settings-do-controle-nao-salva-nem-aplica_2026-12-16/` e
  `docs/bugs/testado/xbsx2-controle-morto-dentro-do-jogo-pad1-sem-vinculos-no-primeiro-boot_2026-12-16/`.
- Dados do app de teste: `%LOCALAPPDATA%\Packages\<familia do pacote de teste>\LocalState` (`inis\PCSX2.ini` etc.).
- Nunca: desinstalar ou limpar os dados do XBSX2 do dono; usar BIOS/jogo que nao esteja ja na maquina; publicar.
- Ao fim, desinstalar so o pacote de teste que a sessao instalou.

## Finalizacao

- Publicacao e do dono (`publish-xbsx2.ps1 -Announce` ou `build-and-upload.ps1`); o motor nao publica
  (`publicacao: null`). Depois do anuncio, o `contrato-publicacao.ps1` poe a tag `publicado/<versao>`, roda
  `pipeline.py gerar --finalizacao` (move a demanda publicada para `no-ar/` e commita so isso) e o
  `problemas_corrigidos.py --gatilho xbsx2`.
- Antes de fechar: o doc da demanda diz o que foi provado no Windows e o que so o console/cliente confirma.

## Template de bug

```
# Bug: <o que o cliente ve, numa frase>

- **Detectado em:** AAAA-MM-DD, <chamado #N / telemetria / leitura de codigo>
- **Origem:** <cliente, versao, console One/Series> ; reproduzido? sim/nao
- **Classe:** <falha funcional | crash | desempenho | mensagem errada>
- **Severidade:** <alta | media | baixa>   **Complexidade:** <alta | media | baixa>

## Sintoma, na ordem que o cliente viveu
## Evidencia
## Causa raiz
## Analise antes da correcao (AAAA-MM-DD)
### Simbolos abertos
### Comandos que provaram
### Hipoteses descartadas
## Tarefas
- **T1:** <arquivo::simbolo> — <o que muda>. Prova: <teste no Windows>.
## Resultado do teste (AAAA-MM-DD, no Windows)
```

## Template de feature

```
# Feature: <o que o cliente passa a poder fazer>

- **Pedido em:** AAAA-MM-DD, <por quem>
- **Console:** <One | Series | ambos>

## Problema
## Requisitos (EARS: "Quando <gatilho>, o app deve <resposta>")
## Desenho (arquivos e simbolos tocados; o que vem do upstream)
## Hipoteses descartadas
## Tarefas
- **T1:** <arquivo::simbolo> — <o que muda>. Prova: <teste no Windows>.
## Riscos que so o console mostra
```
