---
movido_por: Luis Tiago - 2026-12-17 - "sim , faça tudo que é necessário"
---
# Bug: "Reset Settings" da página de controles mostra sucesso, mas não salva nem aplica

- **Detectado em:** 2026-12-16, lendo o código durante a correção de `xbsx2-controle-morto-dentro-do-jogo-pad1-sem-vinculos-no-primeiro-boot_2026-12-16.md`
- **Origem:** leitura de código; **não reproduzido**
- **Classe:** falha funcional
- **Severidade:** baixa
- **Complexidade:** baixa
- **Estado:** corrigido em 2026-12-17 (commit `a1112d894`) e testado no Windows; ainda não publicado. Vai junto na próxima versão (T3 do bug do controle morto). Pasta `testado/` desde a migração para o pipeline global (2026-12-17).

## O que o código faz

- `pcsx2/ImGui/FullscreenUI_Settings.cpp::ResetControllerSettings` grava os padrões na configuração em memória e mostra "Controller settings reset to default.", sem chamar `SetSettingsChanged` e sem pegar `Host::GetSettingsLock()`.
- As vizinhas `StartAutomaticBinding` e `DoLoadInputProfile` fazem as duas coisas.
- Sem `SetSettingsChanged`, `FullscreenUI.cpp` não chama `CommitBaseSettingChanges` nem `VMManager::ApplySettings`. O arquivo só é gravado se outra opção mudar depois, ou no destrutor de `INISettingsInterface`, numa saída normal. Se o console encerrar o app, o reset se perde.
- Vem do upstream: `upstream/master` (`642344eb2`) tem o mesmo código.

## Análise antes da correção (2026-12-16)

### Símbolos abertos

- `Host.cpp::GetSettingsLock`: devolve `unique_lock` de um `std::mutex` comum, **não recursivo**. Pegar duas vezes na mesma thread trava o app.
- `ImGuiFullscreen.cpp::DrawMessageDialog`: chama o callback do diálogo dentro de `EndLayout`, fora do escopo da trava que `DrawSettingsWindow` pega. Pegar a trava no callback é seguro.
- `Pad::SetDefaultControllerConfig`, `Pad::SetDefaultHotkeyConfig`, `Pad::MapStandardController`, `SDLInputSource::ResetRGBForAllPlayers`, `USB::SetDefaultConfiguration`: só escrevem no `si` recebido; nenhuma pega a trava. Fora do Xbox, `SetDefaultControllerConfig` também chama `InputManager::GetGenericBindingMapping("Keyboard")`, que só lê `s_input_sources` e não pega a trava.
- `FullscreenUI.cpp` (fim do desenho, logo depois de `EndLayout`): com `s_settings_changed`, chama `Host::CommitBaseSettingChanges` e agenda `VMManager::ApplySettings` na thread da CPU. Ambas pegam a trava, mas o callback já a soltou. Se gravar falhar, `CommitBaseSettingChanges` só registra "Failed to save settings." no log.
- `VMManager::LoadSettings` (via `ApplySettings`): recarrega `Pad`, fontes de entrada e vínculos; é o que faz o reset valer sem reiniciar.
- `SetSettingsChanged(bsi)`: escolhe sozinha entre configuração global e do jogo. A página de controles só existe em `global_pages`.

### Hipóteses descartadas

- **Usar `Host::RequestResetSettings(false, false, true, true, false)`**: faz o mesmo reset (`VMManager::SetDefaultSettings` com `controllers` chama `Pad::SetDefaultControllerConfig` e `USB::SetDefaultConfiguration`; `hotkeys` chama `Pad::SetDefaultHotkeyConfig`), mas grava sempre na camada base, ignorando o `.ini` do jogo, e no UWP (`main.cpp`) só chama `ApplySettings` com jogo aberto. O mecanismo que as funções vizinhas já usam (`SetSettingsChanged`) cobre os dois casos com duas linhas.
- **Mandar o reset para a thread da CPU**, como `StartAutomaticBinding`: aquela precisa consultar o dispositivo; aqui nada consulta.

## Tarefas

- **T1 (feita):** `ResetControllerSettings` pega `Host::GetSettingsLock()` antes dos resets e chama `SetSettingsChanged(dsi)` depois. Prova: seção "Resultado do teste" abaixo (substitui a prova proposta na abertura do doc: trocar um botão, resetar, matar o processo e conferir o `PCSX2.ini`).

## Resultado do teste (2026-12-17, no Windows)

Build `Release AVX2` reempacotado com identidade separada (`XBSX2.ResetTest`, assinado com `pcsx2-uwp_TemporaryKey.pfx`; o modo desenvolvedor está desligado, então não dá para registrar a pasta solta). O `.ini` de teste era o da instalação local com `Cross = Keyboard/Z` no `[Pad1]` e `TogglePause = Keyboard/P`.

Passos: Settings → Controller Settings → Reset Settings → Sim, e `Stop-Process -Force` 1,5 s depois.

- `PCSX2.ini` gravado às 00:38:18, antes de matar o processo: `Cross = Keyboard/Z` sumiu, `[Pad1]` ficou com os 27 vínculos `SDL-0/...` e `TogglePause` voltou a `Keyboard/Space`.
- `emulog.txt` registra "Applying settings..." no momento do reset, ou seja, a configuração foi aplicada sem reiniciar.
- **Perfil One (`Release`, `pcsx2-uwpx64.exe`), 2026-12-17 10:35:** mesmo roteiro e mesmo resultado: `.ini` gravado antes de matar o processo, `Cross = SDL-0/FaceSouth`, 27 vínculos no `[Pad1]`, `TogglePause = Keyboard/Space` e "Applying settings..." no log.
- Os avisos `Invalid binding: 'Keyboard/Tab'` (e outros dois atalhos de teclado) já aparecem no boot, antes do reset. São de outro problema, sem relação com esta correção.

**Não testado:** o build desktop (Qt), que não está configurado nesta máquina; o arquivo alterado também entra nele. O mesmo roteiro na versão publicada (2.0.9.1), como controle. A falha antiga continua sem reprodução, e a conclusão vem do código.

**Cuidado para o próximo teste de UI:** o script de teclado precisa conferir, antes de cada tecla, que a janela em foco é a do app. Nesta sessão, uma rodada sem essa checagem mandou ↓ ↓ Enter para outra janela.
