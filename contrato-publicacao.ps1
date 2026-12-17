<#
.SYNOPSIS
    (AI-assisted) Contrato de publicacao do XBSX2: tag publicado/<versao> e problemas conhecidos do DSG.

.DESCRIPTION
    Carregado por dot-source pelos dois publicadores (build-and-upload.ps1 e publish-xbsx2.ps1).
    Demanda docs/manutencao/testado/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao.md (EARS-17 do
    digitalstoregamesproject). Depois do version.json no ar, nesta ordem:
      1. tag anotada publicado/<versao> no commit lido ANTES do build, enviada ao origin;
      2. pipeline.py gerar --finalizacao (pipeline-global; o projeto tem o adaptador .pipeline/ desde
         2026-12-17) e commit so do que o gerador mudou em docs/;
      3. problemas_corrigidos.py --executar --gatilho xbsx2 (tela whatsapp-problemas do DSG).
    Nada aqui lanca depois do anuncio: falha vira AVISO.
    Porte do publish-guard.ps1::Complete-PublishContract do Lemuroid (4711e2d).
#>

# Registro do build: uma linha "<commit> <sha256 do pacote>" por pacote construido, em AppPackages\ (ignorado
# pelo git; dist\ e rastreado e o registro apareceria no git status). O -SkipBuild acha o commit pelo sha256.
$script:PublishRecordName = 'publicacao-commits.txt'
$script:PublishRecordMax = 60

function Invoke-PublishGit {
    <#
    .SYNOPSIS
    Roda o git na raiz e devolve as linhas da saida; lanca se o codigo nao estiver em OkCodes.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string[]]$GitArgs,
        [int[]]$OkCodes = @(0)
    )
    $savedEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'   # no 5.1, stderr de executavel nativo com Stop vira excecao
    $savedEnc = $null
    try { $savedEnc = [Console]::OutputEncoding; [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false) } catch { $savedEnc = $null }
    $savedLiteral = $env:GIT_LITERAL_PATHSPECS
    $savedPrompt = $env:GIT_TERMINAL_PROMPT
    try {
        $env:GIT_LITERAL_PATHSPECS = '1'
        $env:GIT_TERMINAL_PROMPT = '0'
        $out = & git -C $RepoRoot -c core.quotepath=false @GitArgs 2>&1
        $code = $LASTEXITCODE
    } finally {
        $env:GIT_LITERAL_PATHSPECS = $savedLiteral
        $env:GIT_TERMINAL_PROMPT = $savedPrompt
        if ($null -ne $savedEnc) { try { [Console]::OutputEncoding = $savedEnc } catch { } }
        $ErrorActionPreference = $savedEap
    }
    $stdout = @($out | Where-Object { $_ -isnot [System.Management.Automation.ErrorRecord] } | ForEach-Object { [string]$_ })
    $stderr = @($out | Where-Object { $_ -is [System.Management.Automation.ErrorRecord] } | ForEach-Object { [string]$_ })
    if ($OkCodes -notcontains $code) {
        $detail = (($stderr + $stdout) -join ' ').Trim()
        if ($detail.Length -gt 400) { $detail = $detail.Substring($detail.Length - 400) }
        throw "git $($GitArgs[0]) saiu $code`: $detail"
    }
    return $stdout
}

function Get-PublishBuildCommit {
    <#
    .SYNOPSIS
    Commit (sha completo) de onde o build vai sair, lido ANTES do build, e o que esta sujo e entra no pacote
    sem entrar na tag.

    .DESCRIPTION
    Devolve [PSCustomObject] @{ Commit; Dirty = [string[]]; Reason }. Commit $null sem git, quando RepoRoot nao e
    a raiz do repositorio ou quando o git falha; Reason diz por que. Dirty lista o rastreado e mudado fora de
    docs/ e dist/, sem o pcsx2-uwp/Package.appxmanifest (o bump). Nunca lanca.
    #>
    param([Parameter(Mandatory = $true)][string]$RepoRoot)
    $result = [PSCustomObject]@{ Commit = $null; Dirty = [string[]]@(); Reason = '' }
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { $result.Reason = 'git nao encontrado'; return $result }
    try {
        $top = @(Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('rev-parse', '--show-toplevel'))
        $topFull = [IO.Path]::GetFullPath(([string]$top[0]).Trim()).TrimEnd('\', '/')
        $rootFull = [IO.Path]::GetFullPath($RepoRoot).TrimEnd('\', '/')
        if ($topFull -ne $rootFull) { $result.Reason = "$RepoRoot nao e a raiz de um repositorio git"; return $result }
        $head = @(Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('rev-parse', 'HEAD'))
        $result.Commit = ([string]$head[0]).Trim()
        $status = @(Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('status', '--porcelain', '--untracked-files=no'))
        $result.Dirty = [string[]]@($status | Where-Object { $_.Length -gt 3 } | ForEach-Object { $_.Substring(3) } |
            Where-Object { $_ -notlike 'docs/*' -and $_ -notlike 'dist/*' -and $_ -ne 'pcsx2-uwp/Package.appxmanifest' })
    } catch {
        $result.Commit = $null
        $result.Reason = $_.Exception.Message
    }
    return $result
}

function Show-PublishBuildCommit {
    <#
    .SYNOPSIS
    Le o commit do build (Get-PublishBuildCommit), avisa o que for preciso e devolve o sha ou $null. Nunca lanca.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string]$VersionName
    )
    $bc = Get-PublishBuildCommit -RepoRoot $RepoRoot
    if (-not $bc.Commit) {
        Write-Host "AVISO: commit do build desconhecido ($($bc.Reason)): a publicacao nao vai por a tag publicado/$VersionName." -ForegroundColor Yellow
    } elseif ($bc.Dirty.Count -gt 0) {
        Write-Host "AVISO: mudancas sem commit entram no pacote, mas nao na tag publicado/$VersionName ($($bc.Commit.Substring(0, 10))):" -ForegroundColor Yellow
        $bc.Dirty | Select-Object -First 10 | ForEach-Object { Write-Host "  $_" -ForegroundColor Yellow }
    }
    return $bc.Commit
}

function Get-PublishRecordPath {
    param([Parameter(Mandatory = $true)][string]$RepoRoot)
    return (Join-Path (Join-Path $RepoRoot 'AppPackages') $script:PublishRecordName)
}

function Save-PublishBuildRecord {
    <#
    .SYNOPSIS
    Registra "<commit> <sha256>" de cada pacote construido. Linha do mesmo sha256 e trocada. Nunca lanca.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RecordPath,
        [Parameter(Mandatory = $true)][string]$Commit,
        [Parameter(Mandatory = $true)][string[]]$Files
    )
    try {
        $shas = @($Files | ForEach-Object { (Get-FileHash -LiteralPath $_ -Algorithm SHA256).Hash.ToLower() } | Select-Object -Unique)
        $keep = @()
        if (Test-Path -LiteralPath $RecordPath) {
            $keep = @([IO.File]::ReadAllLines($RecordPath) | Where-Object {
                $p = ([string]$_).Trim() -split '\s+'
                $p.Count -eq 2 -and $shas -notcontains $p[1].ToLower()
            })
        }
        $lines = @($keep) + @($shas | ForEach-Object { "$Commit $_" })
        if ($lines.Count -gt $script:PublishRecordMax) { $lines = @($lines | Select-Object -Last $script:PublishRecordMax) }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $RecordPath) | Out-Null
        [IO.File]::WriteAllText($RecordPath, (($lines -join "`n") + "`n"), (New-Object System.Text.UTF8Encoding($false)))
    } catch {
        Write-Host "AVISO: registro do commit do build nao gravado ($($_.Exception.Message)); um -SkipBuild depois fica sem tag." -ForegroundColor Yellow
    }
}

function Read-PublishBuildRecord {
    <#
    .SYNOPSIS
    Commit de onde sairam os pacotes, pelo sha256 de cada um no registro do build.

    .DESCRIPTION
    Devolve [PSCustomObject] @{ Commit; Reason }. Commit $null se falta o registro, se algum pacote nao esta nele
    (pacote trocado ou construido fora deste script) ou se os pacotes sairam de commits diferentes. Nunca lanca.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RecordPath,
        [Parameter(Mandatory = $true)][string[]]$Files
    )
    $r = [PSCustomObject]@{ Commit = $null; Reason = '' }
    try {
        if (-not (Test-Path -LiteralPath $RecordPath)) { $r.Reason = "sem o registro $RecordPath"; return $r }
        $map = @{}
        foreach ($line in [IO.File]::ReadAllLines($RecordPath)) {
            $p = ([string]$line).Trim() -split '\s+'
            if ($p.Count -eq 2 -and $p[0] -match '^[0-9a-f]{40}$') { $map[$p[1].ToLower()] = $p[0] }
        }
        $commits = @()
        foreach ($f in $Files) {
            $sha = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLower()
            if (-not $map.ContainsKey($sha)) { $r.Reason = "$(Split-Path -Leaf $f) nao esta no registro do build"; return $r }
            $commits += $map[$sha]
        }
        $distinct = @($commits | Select-Object -Unique)
        if ($distinct.Count -ne 1) { $r.Reason = "os pacotes sairam de commits diferentes ($($distinct -join ', '))"; return $r }
        $r.Commit = $distinct[0]
    } catch {
        $r.Commit = $null
        $r.Reason = $_.Exception.Message
    }
    return $r
}

function Resolve-PublishCommit {
    <#
    .SYNOPSIS
    Ponto unico dos dois publicadores, depois de os pacotes estarem em dist\.

    .DESCRIPTION
    Build feito agora (BuildCommit vindo de Show-PublishBuildCommit): grava o registro e devolve o BuildCommit.
    -SkipBuild: devolve o commit do registro, ou $null com aviso. Nunca lanca.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string[]]$Files,
        [Parameter(Mandatory = $true)][bool]$Built,
        [AllowNull()][AllowEmptyString()][string]$BuildCommit,
        [Parameter(Mandatory = $true)][string]$VersionName
    )
    $record = Get-PublishRecordPath -RepoRoot $RepoRoot
    if ($Built) {
        if ($BuildCommit) { Save-PublishBuildRecord -RecordPath $record -Commit $BuildCommit -Files $Files }
        return $BuildCommit
    }
    $read = Read-PublishBuildRecord -RecordPath $record -Files $Files
    if (-not $read.Commit) {
        Write-Host "AVISO: -SkipBuild sem commit conhecido ($($read.Reason)): a publicacao nao vai por a tag publicado/$VersionName." -ForegroundColor Yellow
    }
    return $read.Commit
}

function Invoke-PublishPython {
    <#
    .SYNOPSIS
    Roda um script Python de outro repositorio; devolve @{ Code; Lines }. Lanca se o python nao roda.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$Python,
        [Parameter(Mandatory = $true)][string[]]$ScriptArgs,
        [Parameter(Mandatory = $true)][string]$WorkDir
    )
    $savedEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $savedEnc = $null
    try { $savedEnc = [Console]::OutputEncoding; [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false) } catch { $savedEnc = $null }
    $savedIo = $env:PYTHONIOENCODING
    Push-Location -LiteralPath $WorkDir
    try {
        $env:PYTHONIOENCODING = 'utf-8'
        $out = & $Python @ScriptArgs 2>&1
        $code = $LASTEXITCODE
    } finally {
        Pop-Location
        $env:PYTHONIOENCODING = $savedIo
        if ($null -ne $savedEnc) { try { [Console]::OutputEncoding = $savedEnc } catch { } }
        $ErrorActionPreference = $savedEap
    }
    return [PSCustomObject]@{ Code = $code; Lines = [string[]]@($out | ForEach-Object { [string]$_ }) }
}

function ConvertFrom-PorcelainZ {
    <#
    .SYNOPSIS
    Linhas de "git status --porcelain -z --no-renames" -> hashtable caminho -> XY. Porte do publish-guard.ps1 do Lemuroid.
    #>
    param([AllowEmptyCollection()][string[]]$Lines)
    $map = @{}
    $text = (@($Lines) -join "`n")
    foreach ($item in ($text -split "`0")) {
        if ($item.Length -gt 3) { $map[$item.Substring(3)] = $item.Substring(0, 2) }
    }
    return $map
}

function Get-GeneratorChanges {
    <#
    .SYNOPSIS
    Funcao pura (porte do Get-GeneratorChanges do publish-guard.ps1 do Lemuroid): o que commitar depois do
    gerador do pipeline.

    .DESCRIPTION
    Before/After: hashtable caminho -> XY do git status de docs/, antes e depois do gerador. So entra o que mudou de
    estado e o gerador escreve: docs/STATUS.md (se estava limpo), o README.md de uma demanda e os arquivos de uma
    demanda que ele moveu de pasta. Demanda que ja tinha mudanca sem commit fica fora inteira: e de outra sessao.
    Devolve [PSCustomObject] @{ Take = [string[]]; Skipped = [string[]]; Moved = hashtable id -> "velho -> novo" }.
    #>
    param(
        [Parameter(Mandatory = $true)][hashtable]$Before,
        [Parameter(Mandatory = $true)][hashtable]$After
    )
    $rx = '^docs/(bugs|features|manutencao)/([^/]+)/([^/]+)/(.+)$'
    $changed = @{}
    foreach ($k in $After.Keys) {
        if (-not $Before.ContainsKey($k) -or $Before[$k] -ne $After[$k]) { $changed[$k] = $After[$k] }
    }
    $dirtyDemands = @{}
    foreach ($k in $Before.Keys) { if ($k -match $rx) { $dirtyDemands["$($matches[1])/$($matches[3])"] = $true } }

    $left = @{}; $entered = @{}
    foreach ($k in $changed.Keys) {
        if ($k -match $rx) {
            $d = "$($matches[1])/$($matches[3])"
            $target = if ($changed[$k].Contains('D')) { $left } else { $entered }
            if (-not $target.ContainsKey($d)) { $target[$d] = @{} }
            $target[$d][$matches[2]] = $true
        }
    }
    $take = New-Object System.Collections.Generic.List[string]
    $skipped = @{}
    foreach ($k in ($changed.Keys | Sort-Object)) {
        if ($k -match $rx) {
            $d = "$($matches[1])/$($matches[3])"
            if ($dirtyDemands.ContainsKey($d)) { $skipped[$matches[3]] = $true }
            elseif ($left.ContainsKey($d) -or $matches[4] -eq 'README.md') { $take.Add($k) }
        } elseif ($k -eq 'docs/STATUS.md' -and -not $Before.ContainsKey($k)) {
            $take.Add($k)
        }
    }
    $moved = @{}
    foreach ($d in $left.Keys) {
        if ($dirtyDemands.ContainsKey($d)) { continue }
        $old = @($left[$d].Keys)
        $new = @()
        if ($entered.ContainsKey($d)) { $new = @($entered[$d].Keys | Where-Object { $old -notcontains $_ }) }
        if ($old.Count -eq 1 -and $new.Count -eq 1) { $moved[($d -split '/', 2)[1]] = "$($old[0]) -> $($new[0])" }
    }
    return [PSCustomObject]@{
        Take    = [string[]]$take.ToArray()
        Skipped = [string[]]@($skipped.Keys | Sort-Object)
        Moved   = $moved
    }
}

function Complete-PublishContract {
    <#
    .SYNOPSIS
    Os tres passos do contrato de publicacao, depois do anuncio no ar. Nunca lanca.

    .DESCRIPTION
    Commit = sha completo de onde os pacotes sairam ($null = desconhecido: aviso e nada roda). Tag ja no mesmo
    commit (leve ou anotada) segue; noutro commit, aviso e a verificacao nao roda (tag publicada nunca se move).
    Push da tag que falha so avisa: a verificacao le a tag local. SkillsRoot e o $HOME\.claude\skills fixo
    (decisao do dono, 2026-12-10: sem configuracao por maquina); os testes o trocam.
    Devolve [PSCustomObject] @{ Tag; TagPushed; Generator; Problems } com 'ok', 'aviso' ou 'pulado' em Generator e Problems.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string]$VersionName,
        [AllowNull()][AllowEmptyString()][string]$Commit,
        [string]$SkillsRoot = (Join-Path $HOME '.claude\skills'),
        [string]$Product = 'xbsx2',
        [string]$Python = 'python',
        [string]$Remote = 'origin'
    )
    $tag = "publicado/$VersionName"
    $r = [PSCustomObject]@{ Tag = $null; TagPushed = $false; Generator = 'pulado'; Problems = 'pulado' }

    # 1. Tag
    try {
        if (-not $Commit) { throw "nao se sabe de que commit sairam os pacotes (build de outra pasta, pacote trocado ou sem o registro AppPackages\$($script:PublishRecordName))" }
        $existing = @(Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('rev-parse', '-q', '--verify', "refs/tags/$tag^{commit}") -OkCodes @(0, 1))
        $existingSha = if ($existing.Count -gt 0) { ([string]$existing[0]).Trim() } else { '' }
        if ($existingSha -and $existingSha -ne $Commit) {
            throw "a tag $tag ja existe noutro commit ($($existingSha.Substring(0, 10))); tag publicada nunca se move"
        }
        if (-not $existingSha) {
            Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('tag', '-a', $tag, '-m', "XBSX2 $VersionName publicado (AI-assisted)", $Commit) | Out-Null
            Write-Host "  tag $tag criada em $($Commit.Substring(0, 10))" -ForegroundColor Green
        } else {
            Write-Host "  tag $tag ja estava em $($Commit.Substring(0, 10))" -ForegroundColor Green
        }
        $r.Tag = $tag
    } catch {
        Write-Host "AVISO: $($_.Exception.Message). Tag e problemas conhecidos nao foram atualizados." -ForegroundColor Yellow
        Write-Host "AVISO: para refazer: git tag -a $tag <commit do build> -m `"XBSX2 $VersionName publicado`"; git push $Remote $tag; depois rode o problemas_corrigidos.py --executar --gatilho $Product" -ForegroundColor Yellow
        return $r
    }
    try {
        Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs @('push', '-q', $Remote, "refs/tags/$tag") | Out-Null
        $r.TagPushed = $true
        Write-Host "  tag $tag enviada ao $Remote" -ForegroundColor Green
    } catch {
        Write-Host "AVISO: a tag $tag nao foi enviada ($($_.Exception.Message)). Envie com: git push $Remote $tag" -ForegroundColor Yellow
    }

    # 2. Gerador do pipeline-global (move para no-ar/ a demanda publicada) e commit so do que ele mudou.
    # Porte do passo 2 do publish-guard.ps1 do Lemuroid; needs proper testing numa publicacao real.
    try {
        $gen = Join-Path $SkillsRoot 'pipeline-global\scripts\pipeline.py'
        if (-not (Test-Path -LiteralPath $gen)) { throw "gerador do pipeline nao instalado nesta maquina ($gen)" }
        $statusArgs = @('status', '--porcelain', '-z', '--no-renames', '--untracked-files=all', '--', 'docs')
        $before = ConvertFrom-PorcelainZ (Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs $statusArgs)
        $run = Invoke-PublishPython -Python $Python -ScriptArgs @($gen, 'gerar', '--finalizacao', '--projeto', $RepoRoot) -WorkDir $RepoRoot
        foreach ($line in $run.Lines) { if ($line.StartsWith('AVISO:')) { Write-Host "  $line" -ForegroundColor Yellow } }
        if ($run.Code -ne 0) {
            $tail = (($run.Lines | Select-Object -Last 6) -join ' ').Trim()
            throw "o gerador do pipeline saiu $($run.Code): $tail"
        }
        $after = ConvertFrom-PorcelainZ (Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs $statusArgs)
        $ch = Get-GeneratorChanges -Before $before -After $after
        foreach ($id in ($ch.Moved.Keys | Sort-Object)) { Write-Host "  $id`: $($ch.Moved[$id])" -ForegroundColor Green }
        Write-Host "  $($ch.Moved.Count) demanda(s) mudaram de pasta" -ForegroundColor Green
        if ($ch.Skipped.Count -gt 0) {
            Write-Host "AVISO: ja tinham mudanca de outra sessao e ficaram sem commit: $($ch.Skipped -join ', ')" -ForegroundColor Yellow
        }
        if ($ch.Take.Count -gt 0) {
            $new = @($ch.Take | Where-Object { $after[$_] -eq '??' })
            if ($new.Count -gt 0) { Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs (@('add', '--') + $new) | Out-Null }
            $msg = "docs(bugs): gerador do motor apos a publicacao de $tag (AI-assisted)"
            Invoke-PublishGit -RepoRoot $RepoRoot -GitArgs (@('commit', '-q', '-m', $msg, '--') + $ch.Take) | Out-Null
            Write-Host "  commit de docs: $($ch.Take.Count) caminho(s); envie com o ramo (git push $Remote <ramo>)" -ForegroundColor Green
        }
        $r.Generator = 'ok'
    } catch {
        $r.Generator = 'aviso'
        Write-Host "AVISO: demandas publicadas (gerador do pipeline): $($_.Exception.Message)" -ForegroundColor Yellow
    }

    # 3. Problemas conhecidos do DSG
    try {
        $ver = Join-Path $SkillsRoot 'problemas-corrigidos\scripts\problemas_corrigidos.py'
        if (-not (Test-Path -LiteralPath $ver)) {
            throw "verificacao nao instalada nesta maquina ($ver): rode o scripts/bootstrap-maquina.ps1 do retrobatnew"
        }
        $run = Invoke-PublishPython -Python $Python -ScriptArgs @($ver, '--executar', '--gatilho', $Product) -WorkDir $RepoRoot
        foreach ($line in $run.Lines) { Write-Host "  $line" }
        if ($run.Code -ne 0) { throw "saiu com codigo $($run.Code)" }
        $r.Problems = 'ok'
    } catch {
        $r.Problems = 'aviso'
        Write-Host "AVISO: verificacao dos problemas conhecidos: $($_.Exception.Message)" -ForegroundColor Yellow
    }
    return $r
}
