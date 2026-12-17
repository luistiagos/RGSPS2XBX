---
movido_por: Luis Tiago - 2026-12-17 - "quando eu pedi para instalar o pipeline neste projeto convem mover os bugs já feitos para a pasta correta, convem montar toda estrutura utilizada por ele"
---
# Bug: o controle anda nos menus e não responde dentro do jogo, porque o primeiro boot grava o Pad1 sem nenhum botão vinculado

- **Detectado em:** 2026-12-16 22:46 (chamado #612 do painel, sessão `99441394643140@lid`)
- **Origem:** conversa de suporte + leitura de `Pad.cpp::SetDefaultControllerConfig`, `InputManager.cpp::GetGenericBindingMapping`, `main.cpp::InitializeConfig` e `VMManager.cpp::LoadSettings`
- **Classe:** falha funcional
- **Severidade:** alta. Atinge toda instalação nova; o jogo abre e não dá para jogar. Custo medido: pedido de reembolso ~8 min depois do relato.
- **Complexidade:** baixa. Um ponto de código, com prova direta no `PCSX2.ini`.
- **Estado:** corrigido (commit `f2aeff7dd`) e testado no Windows; ainda não publicado. **Não testado:** apertar botões dentro do jogo com controle físico. Faltam T3 (esse teste + versão nova) e T4.
- **Reincidência:** primeira vez (nenhum doc de XBSX2, dsg, Xenia-UWP ou retrobatnew descreve o caso).

## Sintoma, na ordem que o cliente viveu

Xbox One, pacote `xbsx2-one.msixbundle` (2.0.9.1) instalado do zero às 21:04 de 16/12 (UTC-3).

1. `[243353]` *"Baixei um jogo no emulador, e quando fui jogar o controle não funciona."*
2. `[243355]` *"Sim"* (o controle funciona no menu do XBSX2).
3. `[243361]` *"Não responde nada"* e `[243363]` *"Nenhum dos botões funciona"* (dentro do jogo).
4. `[243370]` *"O botão central funciona, foi isso que eu disse"*. O botão do Xbox é do sistema, não do emulador.
5. `[243377]` *"Vou desinstalar tudo, vou querer meu dinheiro de volta."*

## Evidência

- **`PCSX2.ini` gerado pelo nosso app no primeiro boot, nesta máquina** (`%LOCALAPPDATA%\Packages\595c25f0-b370-4d7a-9b14-3027fbd69ecf_1g9r6strnrrk6\LocalState\inis\PCSX2.ini`, de 2026-10-19). `[InputSources]` tem `SDL = true` e `PreferredControllerSource = SDL`. O `[Pad1]` tem só `Type = DualShock2` e os ajustes (`Deadzone`, `AxisScale`...), **sem nenhuma linha de botão** (`Up`, `Cross`, `Start`, `LUp`...).
- O mesmo arquivo tem `OpenPauseMenu = SDL-0/LeftStick & SDL-0/RightStick`: o atalho é gravado como texto fixo, e por isso sobrevive. Só os botões do jogo somem.
- `git diff HEAD -- pcsx2/SIO pcsx2/Input pcsx2/VMManager.cpp` vazio: a árvore local não mexeu nesse caminho.

## Causa raiz

1. `App::Initialize` (`pcsx2-uwp/src/main.cpp`) chama `WinRTHost::InitializeConfig()`. Sem `PCSX2.ini`, ela chama `VMManager::SetDefaultSettings(..., controllers=true, ...)` e salva o arquivo.
2. `Pad::SetDefaultControllerConfig`, no ramo `WINRT_XBOX`, faz `MapController(si, 0, InputManager::GetGenericBindingMapping("SDL-0"))`.
3. `GetGenericBindingMapping` só consulta `s_input_sources[i]` não nulo e inicializado. Quem cria as fontes é `InputManager::ReloadSources`, chamado por `VMManager::LoadSettings` dentro de `CPUThreadInitialize`, na `EmuThread`, que só começa em `App::Run`, **depois** do passo 1.
4. O mapa volta vazio e `TryMapGenericMapping` faz `DeleteValue` em cada botão. O arquivo é salvo assim e nada recria os vínculos nos boots seguintes, porque o `PCSX2.ini` já existe.
5. O menu não usa o `Pad1`, por isso continua respondendo ao controle.

**Origem:** commit `ac7ba11ff` (upstream, 2026-02-17, "FullscreenUI: Add preferred controller source") trocou os vínculos fixos `SDL-0/...` que o `cca22ff76` tinha gravado pela chamada ao automapeador. O upstream continua com o mesmo código em `upstream/master` (`642344eb2`, 2026-11-01): atualizar a base não corrige.

## Contorno para quem já instalou (lido no código, não testado em console)

Configurações do emulador → **Controller Settings** → na porta 1, **Automatic Mapping** → escolher o controle (`SDL-0`). A essa altura as fontes já existem, então o mapa sai completo. Não indicar **Reset Settings**: refaz os vínculos só na memória e pode se perder ao fechar o app (ver `xbsx2-reset-settings-do-controle-nao-salva-nem-aplica_2026-12-16.md`; corrigido no código em 2026-12-17, o aviso vale até a versão nova ser publicada). Conferir os rótulos na versão publicada antes de mandar ao cliente.

## Escopo: o que NÃO é este bug

- Não é controle desconectado nem console travado: o menu respondia e o botão do Xbox também.
- Não é defeito do jogo baixado: o vínculo falta para todos os jogos.
- Não é o `xbsx2-one` em particular: One e Series compilam o mesmo `Pad.cpp`.

## Análise antes da correção (2026-12-16)

### Símbolos abertos

- `Pad.cpp::SetDefaultControllerConfig`: faz `ClearSection("InputSources")` **antes** de ler `PreferredControllerSource`, então o prefixo aqui é sempre `SDL`. As chamadas das portas 2 a 5 não fazem nada: o tipo padrão é `None`, que não tem vínculos.
- `Pad.cpp::MapController` / `TryMapGenericMapping`: com mapa vazio, apaga cada botão e devolve `false`; ninguém confere o retorno.
- `InputManager.cpp::GetGenericBindingMapping`: sem fonte criada, devolve mapa vazio sem log nem erro.
- `SDLInputSource.cpp::GetGenericBindingMapping`: com a fonte criada e sem controle conectado, devolve o mapa padrão, mas com os dois motores em `SDL-0/Haptic`.
- `SDLInputSource.cpp::UpdateMotorState` / `SendRumbleUpdate`: `Haptic` usa sempre o índice 0. Num controle com vibração normal, o motor pequeno sobrescreve o grande.
- `XInputSource.cpp`: os botões se chamam `A/B/X/Y`, e não `FaceSouth/...` como no SDL.
- `VMManager.cpp::HasAnyBindingsForPad` (já existia, `static`): `false` também para tipo `None`. Usada por `WarnAboutUnconfiguredController`, que mostra "Controller 1 has no input bindings configured." ao abrir o jogo. **Esse aviso na tela identifica este bug no atendimento.**
- `main.cpp::InitializeConfig`: roda antes da `EmuThread`; tudo que lê os vínculos (`LoadSettings` em `CPUThreadInitialize`) vem depois.

### Comandos que provaram

- `.ini` local (caminho na seção Evidência): `[Pad1]` com `Type` + 8 ajustes e **0** vínculos; `OpenPauseMenu = SDL-0/...` presente.
- `git show upstream/master:pcsx2/SIO/Pad/Pad.cpp`: mesmo código no upstream.
- `git diff HEAD --stat -- pcsx2/SIO pcsx2/Input pcsx2/VMManager.cpp pcsx2-uwp`: vazio.

### Hipóteses descartadas

- **Voltar aos nomes fixos trocando só o prefixo** (T1 como estava escrita): geraria `XInput-0/FaceSouth`, que o XInput não reconhece. O mapa tem de vir da tabela de cada fonte.
- **Reparar depois que as fontes existirem, com `GetGenericBindingMapping`** (T2 como estava escrita): nesse ponto nenhum evento do SDL foi lido, o controle ainda não está na lista e a vibração sairia como `Haptic`. Também exigiria trava e recarga de vínculos.
- **Criar as fontes antes do `InitializeConfig`**: mudaria a thread e a ordem de início do SDL no console.
- **Teste em `tests/ctest`**: essa suíte compila sem `WINRT_XBOX`, e o CI do UWP não a executa. A prova é o app UWP de verdade.

## Tarefas

- **T1 (feita):** tabela padrão de botões/eixos acessível sem a fonte iniciada (`SDLInputSource` e `XInputSource::GetStandardGenericBindingMapping`, estáticas); `Pad::MapStandardController(si, port)` usa a tabela da fonte ativa + `SmallMotor`/`LargeMotor`; `SetDefaultControllerConfig` passa a chamá-la. Prova: instalação limpa gera `[Pad1]` com os 27 vínculos.
- **T2 (feita):** `VMManager::Internal::RestoreMissingControllerBindings()`, chamada em `InitializeConfig` quando o `.ini` já existe: sem nenhum vínculo no Pad1, mapeia e salva. Prova: `.ini` quebrado ganha os vínculos; `.ini` com um vínculo do usuário ou com Pad1 = `None` não muda; com XInput ativo sai `XInput-0/A`.
- **T3 (pendente):** subir a versão em `pcsx2-uwp/Package.appxmanifest` (o Windows recusa a mesma versão com conteúdo diferente, `0x80073CFB`, e o `history/` do R2 não sobrescreve), e publicar One e Series. Não temos Xbox para testar: antes de publicar, jogar no PC com um controle físico (`run-xbsx2.ps1`; o SDL do pacote só tem o driver WGI, o mesmo usado no console). Depois, confirmar com um cliente que o controle responde no jogo. O índice do controle no console deixou de ser dúvida (ver Revisão).
- **T4 (pendente):** mandar a receita do contorno ao agente: ver o doc do dsg `2026-12-16-agente-ps2-xbox-one-sem-receita-para-controle-morto-no-jogo-nem-para-falha-do-catalogo-xbsx2.md`.

## Resultado dos testes (2026-12-16, no Windows, pacote com identidade separada `XBSX2.PadBugTest`)

Os dois perfis compilam (`run-xbsx2.ps1 -Configuration 'Release AVX2' -NoInstall` e `'Release'`). Vínculos no `[Pad1]` depois de abrir o app:

| Caso | Publicado (2.0.9.1) | Corrigido |
|---|---|---|
| Instalação limpa | **0** | **27** (Series e One) |
| Atualização por cima do `.ini` quebrado | 0 | **27** (Series e One); só essas 27 linhas mudam |
| Segundo boot depois do reparo | - | arquivo inalterado |
| `.ini` com um único vínculo do usuário | - | arquivo inalterado |
| Pad1 = `None` | - | arquivo inalterado |
| XInput ligado e preferido, ou só XInput ligado | - | 27 em `XInput-0/...` (`Cross = XInput-0/A`) |
| SDL e XInput ligados, SDL preferido | - | 27 em `SDL-0/...` |
| Aviso "Controller 1 has no input bindings configured." ao abrir um jogo | aparece | não aparece |

Nenhum vínculo `SDL-0/...` ou `XInput-0/...` saiu como "Invalid binding" no `emulog.txt`.

**Não testado:** apertar botões dentro do jogo. Não havia controle físico nesta máquina, e o controle virtual do Windows (`InputInjector`) não chegou ao app. Fica para a T3.

## Revisão da correção (2026-12-16)

Conferido, sem defeito:

- **Índice do controle:** no SDL do pacote (`SternXD/SDL3-uwp`, ramo `uwp-3.4.12`), `WGI_JoystickGetDevicePlayerIndex` devolve sempre 0, e `SDLInputSource::OpenDevice` usa o menor número livre se ele já estiver em uso. Com **um** controle ligado, ele é sempre `SDL-0`.
- **Menu:** `InputManager::PreprocessEvent` usa a tabela fixa do SDL antes dos vínculos do Pad1; preencher o Pad1 não muda a navegação.
- **Ponteiro nulo:** `Pad::SetControllerState` não checa nulo e agora roda também no menu. `LoadSettings` recria os pads antes de qualquer leitura de controle: em `CPUThreadInitialize`, no fim de `VMManager::Shutdown` e, se o jogo não abrir, via `close_state` → `ApplySettings`.
- **Formato:** `clang-format` nas linhas alteradas; só mudou o recuo de uma expressão em `Pad.cpp`.

Limites conhecidos, não corrigidos:

- **Dois controles ligados:** o menu aceita os dois, mas o jogo só aceita o `SDL-0` (a porta 2 vem desligada). O cliente pode ver o mesmo sintoma com o outro controle. **No atendimento, pedir para deixar só um controle ligado.**
- **Um só botão mapeado à mão:** o reparo não age, para não mexer na escolha do usuário. Automatic Mapping resolve.
- **Perfil de controle salvo com o defeito:** o reparo só trata a configuração global. Um jogo que use esse perfil continua sem controle, e o aviso na tela não aparece. Refazer o perfil.
- **Quem apagar todos os vínculos do Pad1 de propósito** os terá de volta no próximo boot. Para desligar a porta, usar o tipo "Not Connected".
