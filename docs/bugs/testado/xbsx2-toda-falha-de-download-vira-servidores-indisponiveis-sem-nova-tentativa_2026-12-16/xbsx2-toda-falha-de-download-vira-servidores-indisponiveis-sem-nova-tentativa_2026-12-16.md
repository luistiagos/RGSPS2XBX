---
movido_por: Luis Tiago - 2026-12-17 - "quando eu pedi para instalar o pipeline neste projeto convem mover os bugs já feitos para a pasta correta, convem montar toda estrutura utilizada por ele"
---
# Bug: qualquer falha de download do catálogo aparece como "Servidores de download indisponíveis", sem a causa e sem nova tentativa

- **Detectado em:** 2026-12-16 22:46 (chamado #612 do painel, sessão `99441394643140@lid`)
- **Origem:** conversa de suporte + leitura de `pcsx2/RomDownloader.cpp::ProcessJob`, `::PerformStreamingDownload` e `::ResolveSources`
- **Classe:** diagnóstico + falha funcional
- **Severidade:** média. O aviso fez o cliente trocar o download na TV por 25 min de download e extração no PC, sem chegar a um jogo.
- **Complexidade:** baixa para a mensagem; média para a nova tentativa automática
- **Estado:** corrigido (commit `696ec31da`) e testado no Windows; ainda não publicado nem confirmado num console.
- **Reincidência:** primeira vez. Nas conversas de suporte só o #612 cita "servidores indisponíveis" no XBSX2 (consulta abaixo).
- **Investigação aprofundada:** 2026-12-17 (seções "Investigação de 2026-12-17" em diante)

## Sintoma, na ordem que o cliente viveu

Console: **Xbox One** (o cliente instalou o `xbsx2-one.msixbundle`, msg `[243xxx]` "Baixa a versão certa do Xbox One"), app recém-reinstalado.

1. `[243197]` *"Abriu, só que os jogos que quero jogar, aparece que servidores estão indisponíveis para download."* (21:04, UTC-3)
2. `[243206]` *"Need for speed most wanted"*
3. `[243353]` *"Baixei um jogo no emulador"* (21:32): o mesmo app baixou um jogo depois.
4. *"agora que funciona, não consigo baixar os jogos, os que baixam não consigo jogar"*: **alguns jogos baixaram e outros não** na mesma sessão. A falha depende do jogo ou do momento, não é o app inteiro sem rede.

## Evidência (2026-12-16)

- **O servidor respondia quando medi** (2026-12-16, ~22:50 UTC-3): as 3 entradas "Need for Speed - Most Wanted" e as 4 de "God of War" do `bin/resources/catalog_manifest_ps2.txt` devolveram HTTP 206, e as 5 em `.chd` começam com a assinatura `MComprHD`.
- As 2.259 entradas do catálogo apontam todas para o Hugging Face (1.869 em `ps2chd`, 253 em `ps2`, 132 em `ps2mod`, 5 em `ps2md`).
- A versão do cliente é a 2.0.9.1, a publicada.

## Causa provada (a mensagem)

O toast final de `ProcessJob` é fixo: *"Não foi possível baixar '{}'. Servidores de download indisponíveis."* Ele ignora `job.errorMessage` e sai igual para falha de conexão, resposta HTTP fora de 200/206, leitura interrompida, transferência incompleta, erro ao abrir o `.part`, **falta de espaço** e **erro de gravação no disco**.

- `WinHttpSendRequest`/`ReceiveResponse`, o código HTTP e o `WinHttpReadData` só vão para o `Console`; não preenchem `errorMessage`. A aba Fila mostra então *"Falha ao baixar após esgotar fontes disponíveis."*
- `ResolveSources` devolve só a URL do próprio item quando ela existe. Com uma fonte só, o laço de `ProcessJob` tenta **uma vez** e desiste: uma queda de rede de um instante já vira "servidores indisponíveis". O `.part` fica no disco e a retomada só acontece se o cliente mandar baixar de novo.

## Investigação de 2026-12-17: por que o download falha

### O código analisado é o que o cliente roda

`pcsx2/RomDownloader.cpp` tem 301 linhas fora de commit, editadas em 2026-11-30 14:38; o pacote 2.0.9.1 de `dist/` é de 2026-11-30 18:55. O `.exe` do `dist/xbsx2.msixbundle` contém as strings dessa versão (`"Pausado (Emulação em andamento)"`, `"Retomando download..."`, `"Verificando espaço livre..."`) e não contém a antiga (`"...ou solicitado pelo usuário"`). Prova: extrair o bundle e `grep -a` nas strings. (O bundle do Xbox One, `xbsx2-one`, é da mesma publicação; não extraí.)

### Símbolos abertos

- `RomDownloader.cpp::PerformStreamingDownload` — uma requisição por chamada, sessão WinHTTP nova, `WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY`, timeouts 15/15/20/20 s, `WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS` (o WinHTTP segue o 302 sozinho; o laço manual de redirect nunca vê 302). Retoma pelo tamanho do `.part` com `Range: bytes=N-`. Em erro: fecha os handles e devolve `false`; só preenche `errorMessage` em 5 dos 11 pontos de saída.
  - **Pausa:** o laço de leitura fica parado em `while (m_pause_requested) sleep(200ms)` **com a conexão aberta**, sem ler.
  - **Fim de stream:** `bytes_read == 0` encerra com `success = true`; depois, `downloadedBytes < totalBytes` devolve `false` ("Incomplete transfer") sem mensagem.
  - **Espaço:** `CheckFreeSpace` falha → `status = Failed`, `errorMessage` = texto de espaço e `Host::ReportInfoAsync("Armazenamento Insuficiente", ...)`.
- `pcsx2-uwp/src/main.cpp::Host::ReportInfoAsync` (linha 668) — **no Xbox só grava no log** (`INFO_LOG`), não mostra nada. O mesmo vale para `ReportErrorAsync`.
- `RomDownloader.cpp::ProcessJob` — uma tentativa por fonte; qualquer falha que não seja cancelamento cai no `else` final com o toast fixo de "servidores indisponíveis". Na falta de espaço o `status == Failed` só encerra o laço: o toast é o mesmo.
- `RomDownloader.cpp::OnVMStarting` — ao abrir um jogo, pausa o download em andamento (`m_paused_by_vm`); `OnVMDestroyed` retoma ao sair do jogo.
- `common/FileSystem.cpp::RenamePath` (Windows) — `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)`; falha se o destino estiver em uso. Aí o `.part` completo fica no disco.
- `common/Console.cpp::Log::SetFileOutputLevel` — abre `LocalState\logs\emulog.txt` com `"wb"`: **o log é zerado a cada abertura do app**. O log da falha do #612 já se perdeu nas reaberturas seguintes; pedir ao cliente não adianta.
- `FullscreenUI.cpp` (aba Fila, ~linha 3779) — job com falha mostra `errorMessage` em vermelho e os botões "Tentar Novamente" (`RetryDownload`) e "Remover".
- `FullscreenUI.cpp::GetCatalogCover` — capa baixada sob demanda, uma thread por capa, só das visíveis (`ItemAdd` recorta o resto; ~15 por tela).

### Medições (sonda WinHTTP com as mesmas chamadas e opções do app)

Sonda: `tests/romdownloader/winhttp_probe.py` (chama o `winhttp.dll` com o mesmo UA, proxy automático, timeouts, redirect ALWAYS, `Range` e blocos de 128 KB; descarta os bytes). Arquivo: `Need for Speed - Most Wanted (USA) (v1.01).chd`, 3.025.438.146 bytes. Medido deste PC (Brasil) em 2026-12-17 ~13:40 UTC-3.

| Teste | Comando | Resultado |
|---|---|---|
| 1º salto (sem seguir redirect) | `winhttp_probe.py headers <URL>` | 302 para `us.aws.cdn.hf.co/xet-bridge-us/...` assinado, `Expires` = +3.600 s; POP `GRU1-P3`. **`RateLimit-Policy: "fixed window";"resolvers";q=3000;w=300`** e `RateLimit: "resolvers";r=2999;t=64` |
| Download do início | `winhttp_probe.py read <URL> --max-mb 64` | 200, primeiro byte em 0,69 s, ~12 MB/s |
| Download completo | `winhttp_probe.py read <URL>` | 3.025.438.146 bytes em 198 s (~14,5 MB/s), **maior intervalo entre blocos: 0,51 s** |
| Retomada no fim do arquivo | `winhttp_probe.py read <URL> --range 3000000000` | 206, `Content-Range: bytes 3000000000-3025438145/3025438146`: o `Range` sobrevive ao redirect |
| Retomada com `.part` completo | `winhttp_probe.py read <URL> --range 3025438146` | **416**, `Content-Length: 0`, **sem `Content-Range`** (o app não tem como saber o tamanho total) |
| Pausa com a conexão aberta | `winhttp_probe.py pause <URL> --pause-after-mb 4 --pause-secs S --max-mb 96` | S = 10, 20, 30, 45 s: continua. **S = 60 s: fim de stream após 37.364.851 bytes; S = 90 s: após 18.047.588 bytes.** O `WinHttpReadData` devolve sucesso com 0 bytes, não erro |

| Pausa longa | mesmo comando, S = 300 e 900 | 300 s: fim de stream após 27.185.478 bytes. 900 s: `WinHttpReadData` erro **12002 (TIMEOUT)** depois de 20 s esperando |
| Catálogo inteiro | `tests/romdownloader/catalog_sweep.py bin/resources/catalog_manifest_ps2.txt saida.csv` (HEAD sem seguir redirect, ~3/s) | **2.259 de 2.259 respondem 302** (nenhum link morto). Tamanho (`X-Linked-Size`): mediana 1,51 GB, máximo 7,95 GB, 72 acima de 4 GB |

### Causas provadas (cada uma termina em "Servidores de download indisponíveis")

1. **Pausa de mais de ~1 minuto mata o download.** O servidor fecha a conexão parada entre 45 e 60 s; o app só percebe ao retomar, lê o que estava no buffer, recebe fim de stream e cai em "transferência incompleta". Disparam a pausa: abrir um jogo durante o download (`OnVMStarting`, automático), o botão "Pausar" da Fila e o app suspenso pelo Xbox (tela inicial, Quick Resume, console em repouso; o app não trata `Suspending`). Reproduzido no PC com a mesma API.
2. **Falta de espaço aparece como "servidores indisponíveis".** O texto de espaço vai para `Host::ReportInfoAsync`, que no Xbox só grava no log; o toast é o genérico. A aba Fila mostra o texto certo, em vermelho. Explica "uns baixam, outros não" (jogo grande falha, pequeno baixa). Lido no código; não reproduzido num console.
3. **`.part` completo vira falha permanente daquele jogo.** Se o rename do `.part` falha (arquivo em uso) ou o app morre entre o fim e o rename, a próxima tentativa pede `Range` a partir do tamanho total, recebe 416 e falha. O `.part` nunca é apagado (só no cancelamento), então "Tentar Novamente" repete o 416 para sempre.
4. **Qualquer falha de rede ou HTTP, uma vez só.** DNS, conexão, TLS, 20 s sem dados, 429, 5xx: uma tentativa por fonte, e cada jogo tem uma fonte só.
5. **Erro local de gravação** (abrir o `.part`, `fwrite`) também sai como "servidores indisponíveis".

### Hipóteses descartadas

- **Servidor do Hugging Face fora do ar ou lento hoje:** download completo de 2,8 GB sem nenhuma travada acima de 0,51 s; primeiro byte em 0,7 s.
- **Cota do Hugging Face esgotada pelo próprio app:** a cota anônima é de 3.000 resoluções por IP a cada 5 min. O app gasta 1 por tentativa de download, e **as capas não vêm do Hugging Face** (hosts das capas no manifesto: `images.igdb.com` 1.023, `db.hfsplay.fr` 788, `raw.githubusercontent.com` 202, `dubsgamer.com` 187, outros 56). Fica possível só com IP compartilhado por muitos (CGNAT), o que não dá para medir daqui.
- **Rajada de capas disputando a rede com o download:** só as capas visíveis são pedidas (~15 por tela), cada uma de alguns KB.
- **Assinatura do link da CDN expirando no meio:** o link vale 1 h, mas é validado só no pedido; cada tentativa do app resolve o link de novo no Hugging Face.
- **Laço manual de redirect:** nunca roda, porque o WinHTTP segue o 302 sozinho (`REDIRECT_POLICY_ALWAYS`). Observação não verificada: se um dia rodar, o `WinHttpCrackUrl` sem buffer de `lpszExtraInfo` perderia a query string assinada. Não mexer nisso nesta correção.

### Por que falhou no console do #612: não determinado

O log de 2026-12-16 foi apagado pelas reaberturas do app. Compatíveis com a conversa: falta de espaço num Xbox One (causa 2: "uns baixam, outros não"), rede instável (causa 4) ou pausa/suspensão (causa 1). A causa 3 é improvável (app recém-instalado, sem `.part` antigo). A correção cobre as três; depois dela, um novo relato já traz o motivo certo no aviso.

## Mensagens ao cliente: padrão do retrobatnew

Referência: `retrobatnew/source/docs/funcionamentos/superficie-de-usuario.md` §4.1 (decisão do dono de 2026-12-14) e a regra do produto em `retrobatnew/source/AGENTS.md` ("o usuário é leigo").

- Falha de link, servidor ou rede, **depois de esgotadas as tentativas automáticas**: frase única *"Não foi possível fazer o download, tente novamente mais tarde."* Sem nome de fonte, host, URL nem código.
- Aviso em segundo plano no formato `<jogo>: <motivo>` (o toast).
- Problema que o cliente resolve no próprio aparelho (espaço, gravação) mantém texto próprio, dizendo o que aconteceu e o que fazer.
- Primeiro tentar resolver sozinho; só depois avisar. Cancelar não é falha.
- O motivo técnico vai só para o log, numa linha `RomDownloader: motivo tecnico da falha final: ...` (o XBSX2 não reporta à telemetria).

## Tarefas

- **T1 — tentar sozinho antes de avisar** (`RomDownloader.cpp::ProcessJob`, `::PerformStreamingDownload`; `RomDownloader.h`). Cada tentativa devolve um resultado classificado (concluído, pausado, cancelado, falha temporária, falha definitiva) em vez de `bool`. Falha temporária (rede, 403/429/5xx, fim de stream antes da hora) tenta de novo a mesma URL, retomando pelo `.part`, com esperas de 2, 5, 10 e 20 s; o contador zera quando a tentativa avançou bytes. Desiste após 5 tentativas seguidas sem avanço. Falha definitiva (404/410/401, URL inválida, espaço, gravação) não repete. A espera obedece cancelar e sair. Prova: servidor local que derruba a conexão no meio e devolve 503 duas vezes; o download termina sozinho e o arquivo confere byte a byte.
- **T2 — pausar fecha a conexão; retomar reconecta pelo `.part`** (`PerformStreamingDownload`, laço de leitura; `ProcessJob`). Prova: pausar 70 s no meio (mais que o corte de ~60 s medido) e retomar; o download termina com o arquivo íntegro, e o servidor recebe um `Range` depois da pausa.
- **T3 — 416 com `.part` existente apaga o `.part` e recomeça do zero** (`PerformStreamingDownload`). Prova: `.part` do tamanho total no disco; o download termina em vez de falhar.
- **T4 — mensagens no padrão do retrobatnew** (`ProcessJob`, `PerformStreamingDownload`). Toast e aba Fila com a frase única para falha de rede/servidor/link (inclusive "nenhuma fonte compatível"); falta de espaço e erro de gravação com texto próprio **no toast** (hoje só no log); rename que falha com texto de leigo; motivo técnico numa linha do log. Prova: os casos acima no teste local, conferindo o texto de `errorMessage` e o do toast.
- **Substitui a T3 antiga** ("dizer para tentar de novo pela aba Fila"): o padrão do retrobatnew manda "tente novamente mais tarde", e a aba Fila já tem o botão "Tentar Novamente".

## Implementação (2026-12-17) — T1 a T4 feitas (commit `696ec31da`)

- `RomDownloader.h`: `Job::technicalError` (só log) e `Manager::AttemptResult` (`Completed`, `Paused`, `Stopped`, `Retryable`, `Fatal`); `PerformStreamingDownload` devolve `AttemptResult`.
- `RomDownloader.cpp::ProcessJob`: laço de tentativas por fonte (esperas 2/5/10/20 s, desiste após 5 seguidas sem crescer o `.part`); pausa espera fora da conexão e reconecta pelo `.part`; `fail_with_toast` mostra `"<jogo>: <motivo>"` e grava `RomDownloader: motivo tecnico da falha final de '<arquivo>': <detalhe>` no log.
- `RomDownloader.cpp::PerformStreamingDownload`: cada saída classificada; 401/404/410 e URL inválida = definitiva; 403/429/5xx, rede e fim de stream antes da hora = temporária; 416 com `.part` = apaga e temporária; espaço e gravação = definitiva com texto próprio; pausa fecha a conexão.
- Textos: `MSG_DOWNLOAD_FAILED` = *"Não foi possível fazer o download, tente novamente mais tarde."*; `MSG_WRITE_FAILED` = *"Não foi possível gravar o jogo no armazenamento do console. Libere espaço e tente novamente."*; `MSG_SAVE_FAILED` = *"O jogo foi baixado, mas não pôde ser salvo no armazenamento. Tente novamente."*; espaço insuficiente mantém o texto que já existia, agora no toast. Status novo durante a espera: *"Reconectando..."*.

### Provas

Teste: `tests/romdownloader/` — `build.bat <pasta de saída>` compila o `pcsx2/RomDownloader.cpp` real com os stubs de `stubs/` e o `common.lib`/`fmt.lib` do build "Release AVX2"; `python run_tests.py <harness.exe> <pasta>` sobe `fault_server.py` e roda os cenários. Resultado em 2026-12-17: **8 de 8 passaram**; repetido no mesmo dia sobre um build limpo do código commitado (Series e One compilam): 8 de 8.

| Cenário | Pedidos ao servidor | Resultado |
|---|---|---|
| `ok` | 1 | concluído, bytes conferidos |
| `drop` (conexão cai em 3 MB) | 2, o 2º com `Range: bytes=3145728-` | concluído, bytes conferidos (T1) |
| `e503` (dois 503) | 3 | concluído em 7,7 s (T1) |
| `e404` | 1 | falha sem repetir; erro e toast com a frase única (T1, T4) |
| `always503` | 5 | desiste em 38 s com a frase única (T1, T4) |
| `partfull` (`.part` completo) | 2: `Range: bytes=8388608-` → 416, depois sem `Range` | concluído (T3) |
| `slow` + pausa de 3 s | 2, o 2º com `Range` | concluído: a pausa fechou a conexão (T2) |
| `huge` (Content-Length de 1 PB) | 1 | falha sem repetir; texto de espaço no toast (T4) |

Download real do Hugging Face com o código novo e **pausa de 70 s** no meio (`harness.exe <URL de Ford Bold Moves Street Racing (USA).chd> <pasta> 160169181 --pause-after-ms 2000 --pause-ms 70000`): concluído, 160.169.181 bytes, começa com `MComprHD`. Com o código antigo a mesma pausa terminava em fim de stream (tabela de medições).

Não provado: comportamento num Xbox real (não há console para teste; confirmar com cliente depois de publicar). O app suspenso pelo Xbox não dispara a pausa: a conexão morre e cai como falha temporária, que agora reconecta pelo `.part`.

## Fora desta correção (registrar à parte)

- O agente de suporte tem resposta pronta para "servidores indisponíveis" ("baixe por fora e copie para a pasta roms"). Quando a correção for publicada, o texto da tela muda: atualizar a base do agente (projeto digitalstoregamesproject), como pede o §6 do `superficie-de-usuario.md` do retrobatnew.
- O log zerado a cada abertura impede o diagnóstico depois do fato.
