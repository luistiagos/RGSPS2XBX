---
movido_por: Luis Tiago - 2026-12-17 - "quando eu pedi para instalar o pipeline neste projeto convem mover os bugs já feitos para a pasta correta, convem montar toda estrutura utilizada por ele"
---
# Demanda: os publicadores do XBSX2 cumprem o contrato de publicação (AI-assisted)

- **Data:** 2026-12-17
- **Pedido:** dono, fila de
  `C:\projects\digitalstoregamesproject\docs\modules\chatbot-whatsapp\changes\2026-12-10-problema-corrigido-pela-publicacao\bastao-ganchos-de-publicacao.md`
  (produto 4). Contrato: EARS-17 da `spec.md` e porta 2 do `design.md` dessa pasta.
- **Estado:** T1 a T3 feitas e testadas (pasta `testado/`, desde a instalação do pipeline global em 2026-12-17;
  antes em `docs/backlog/`). Falta a prova em produção: a próxima publicação do dono, que move esta demanda
  para `no-ar/` pelo passo 2.

## O que muda

Depois de a versão estar anunciada (`version.json` no R2), o publicador:

1. põe a tag anotada `publicado/<versão>` no commit lido **antes do build** e a envia ao `origin`
   (nunca ao `upstream`). Tag já no mesmo commit: segue. Tag noutro commit: avisa e para (tag publicada
   nunca se move);
2. roda `pipeline.py gerar --finalizacao` do pipeline-global e commita só o que o gerador mudou em `docs/`
   (T3; o projeto tem o adaptador `.pipeline/` desde 2026-12-17);
3. roda `python "$HOME\.claude\skills\problemas-corrigidos\scripts\problemas_corrigidos.py" --executar --gatilho xbsx2`.

Falha em
qualquer passo só avisa e nunca muda o código de saída. Sem anúncio (`-DryRun`, `publish-xbsx2.ps1` sem
`-Announce`, falha antes do `version.json`): nada roda.

## Decisões do dono (2026-12-17)

- XBSX2 entra nos mapas de problemas: `support_issue.py::PROJETOS` e `PROJETO_PARA_PRODUTO` (backend do DSG,
  produto `xbsx2`; o deploy é dele), `problemas_corrigidos.py::PROJETOS` (layout antigo, `REPO_XBSX2`) e o mapa
  da máquina do retrobatnew (`env_local.py`, `EnvLocal.ps1`, `.env.example`, roteamento da `triagem-chamados`).
- O produto na origem do problema é `xbsx2`. O app não manda telemetria, então o nome ainda não aparece no
  Log de erros; o mapa vale mesmo assim (`support_issue.py::_validar_origem`: "os do mapa valem sempre").
- O `build-and-upload.ps1` passa a ser versionado por exceção no `.gitignore` (`!/build-and-upload.ps1`); a
  regra `/build*` o escondia.

## Análise (símbolos abertos)

- `build-and-upload.ps1` (634 linhas, lido inteiro). Versão: parâmetro ou `Package.Identity.Version` do
  `pcsx2-uwp\Package.appxmanifest`. Anúncio: `copyto` do `version.json` no PASSO 4/4. Depois dele, a purga
  (`Purge-EdgeCache`) e a conferência pública (`Get-PublishedManifest`) capturam os próprios erros. Com
  `-SkipBuild`, o pacote vem de `AppPackages\` ou, sem ele, de `dist\`. `-DryRun` não anuncia.
- `publish-xbsx2.ps1` (567 linhas, lido inteiro). Só anuncia com `-Announce` (sem ele, `exit 0` depois do
  histórico). Anúncio no PASSO 6/8. A purga do PASSO 7 chama `Invoke-RestMethod` sem `try` com
  `ErrorActionPreference = Stop`: **pode lançar depois do anúncio**, então o gancho vai logo depois do
  `version.json`, antes da purga, nos dois scripts. Com `-SkipBuild`, o pacote vem só de `AppPackages\`.
- `publish-xbx2.ps1` (não rastreado) só repassa os argumentos ao `publish-xbsx2.ps1`.
- `dist\` é rastreado pelo git; `AppPackages\` é ignorado (`.gitignore:143`).
- Modelo: `publish-guard.ps1::Complete-PublishContract` do Lemuroid (`4711e2d`), sem o passo do gerador.

## Como sabe o commit

- Build feito agora: `git rev-parse HEAD` antes do MSBuild. Mudança sem commit fora de `docs/`, `dist/` e do
  manifesto (o bump) vira aviso: entra no pacote e não entra na tag.
- O build grava em `AppPackages\publicacao-commits.txt` (ignorado pelo git) uma linha `<commit> <sha256>` por
  pacote. Com `-SkipBuild`, o commit de cada pacote publicado sai desse registro pelo sha256 do arquivo em
  `dist\`. Pacote sem registro ou pacotes de commits diferentes: commit desconhecido, aviso e nenhuma tag.
- Uma função só para os dois publicadores: `contrato-publicacao.ps1` na raiz, carregado por dot-source.

## Hipóteses descartadas

- Registro `<pacote>.commit` ao lado do pacote, como no Lemuroid: em `dist\` ele apareceria como arquivo novo no
  `git status` (a pasta é rastreada). Um registro só em `AppPackages\`, indexado pelo sha256, serve também ao
  `-SkipBuild` que lê de `dist\`.
- Gancho no fim do script: a purga do `publish-xbsx2.ps1` pode lançar depois do anúncio.
- Commitar o bump do manifesto: recusado no Lemuroid e no ARMSX2; o script não commita nada.

## Tasks

| # | task | prova |
|---|---|---|
| T1 | `contrato-publicacao.ps1` + gancho nos dois publicadores + exceção no `.gitignore` | `tests/publicacao/test-contrato-publicacao.ps1` |
| T2 | XBSX2 nos mapas do DSG (backend e skill) e do retrobatnew | `tests/unit/test_support_issue.py`, `test_problemas_corrigidos.py`, ensaio `problemas_corrigidos.py` sem `--executar` |
| T3 | passo do gerador do pipeline em `contrato-publicacao.ps1::Complete-PublishContract` (porte do `publish-guard.ps1` do Lemuroid) e `problemas_corrigidos.py` decidindo o layout pelo `.pipeline/` | `tests/publicacao/test-contrato-publicacao.ps1`, `test_problemas_corrigidos.py` |

## Execução

- T1, testes (2026-12-17):
  `powershell -NoProfile -ExecutionPolicy Bypass -File tests/publicacao/test-contrato-publicacao.ps1` -> 33 casos
  ok. Funções: tag anotada no commit de antes do build e enviada; tag leve no mesmo commit segue; tag noutro commit
  não se move e a verificação não roda; commit desconhecido; skill ausente; verificação e push que falham; registro
  sha256 -> commit (cópia em `dist\` acha o commit, pacote trocado ou de commits diferentes não). Scripts inteiros,
  com rclone falso no `PATH` e `USERPROFILE` temporário: `build-and-upload.ps1 -SkipBuild` põe a tag em c1 (não no
  HEAD) e roda a verificação depois do `version.json`; `-DryRun` não roda nada; sem registro não há tag e a
  publicação sai 0; verificação que falha não muda o código de saída; `publish-xbsx2.ps1` só roda o gancho com
  `-Announce`. Conferido depois: nenhuma tag `publicado/*` e nenhum `AppPackages\publicacao-commits.txt` no
  repositório real.
- T2, testes (2026-12-17): backend `tests/unit/test_support_issue*.py` -> 124 passed; teste novo
  `test_bug_do_xbsx2_ganha_a_origem_do_mapa_sem_estar_no_log_de_erros` falha com o XBSX2 fora do mapa (mutação) e
  passa com ele. Skill `test_problemas_corrigidos.py` -> 26 passed. retrobatnew `scripts/tests/test_env_local.py`
  verde; `test_sem_caminho_absoluto` falha por `log/2026-11-14_19-58-37.log`, anterior a esta mudança.
  `env_local.py --repo REPO_XBSX2` -> `C:\projects\XBSX2`. Ensaio `problemas_corrigidos.py --gatilho xbsx2` (sem
  `--executar`): 74 problemas lidos, 0 transições, 1 divergência anterior (#72).
- T3, testes (2026-12-17, instalação do pipeline global): `test-contrato-publicacao.ps1` -> 37 casos ok (4 novos:
  `Get-GeneratorChanges` commita a demanda movida e o `STATUS.md`, deixa de fora a demanda já suja, lista o
  movimento; gerador ausente vira aviso). `test_problemas_corrigidos.py` -> 28 passed (commit `f87be676` do
  digitalstoregamesproject: `.pipeline/` na raiz vence o layout do mapa; XBSX2 no layout do pipeline). O passo do
  gerador ainda não rodou numa publicação real.
- Produção: a prova é a próxima publicação do dono (tag `publicado/<versão>` no `origin` e a linha da
  verificação no fim). O mapa do backend só vale depois do deploy dele.
