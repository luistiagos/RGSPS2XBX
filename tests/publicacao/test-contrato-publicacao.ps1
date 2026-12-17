<#
.SYNOPSIS
(AI-assisted) Testa o contrato de publicacao do XBSX2 (contrato-publicacao.ps1) e os dois publicadores inteiros,
num repositorio git temporario, com origin descartavel, rclone falso e verificacao do DSG falsa.

.DESCRIPTION
Demanda docs/manutencao/testado/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao.md. Nada aqui fala com o R2, com o
GitHub nem com o DSG: o origin e um repositorio --bare em %TEMP%, o rclone e um .cmd falso no PATH e o
problemas_corrigidos.py e falso, num USERPROFILE temporario ($HOME do PowerShell filho). As variaveis GIT_* sao
limpas antes (dentro de um hook do git elas apontariam para o repositorio real).

Parte 1, funcoes: tag anotada no commit de antes do build (nao no HEAD) e enviada; tag leve ja no mesmo commit
segue; tag noutro commit nao se move e a verificacao nao roda; commit desconhecido; skill ausente; verificacao que
falha; push que falha; registro do build (sha256 -> commit). Em todos o gancho nunca lanca.
Parte 2, scripts inteiros (-SkipBuild, sem MSBuild): build-and-upload.ps1 poe a tag e roda a verificacao depois
do version.json; -DryRun nao roda nada; sem registro do build nao ha tag; verificacao que falha nao muda o codigo
de saida; publish-xbsx2.ps1 so roda o gancho com -Announce.

.EXAMPLE
powershell -NoProfile -ExecutionPolicy Bypass -File tests/publicacao/test-contrato-publicacao.ps1
#>
$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath("$PSScriptRoot/../..")
. (Join-Path $repoRoot 'contrato-publicacao.ps1')

foreach ($v in @(Get-ChildItem Env: | Where-Object { $_.Name -like 'GIT_*' })) { Remove-Item -LiteralPath "Env:$($v.Name)" }

$script:passed = 0
function Fail([string]$Name, [string]$Detail) {
    Write-Host "FALHOU: $Name" -ForegroundColor Red
    Write-Host "  $Detail" -ForegroundColor Red
    exit 1
}
function Assert-True([string]$Name, [bool]$Condition, [string]$Detail = '') {
    if (-not $Condition) { Fail $Name $Detail }
    $script:passed++
    Write-Host "ok   $Name" -ForegroundColor Green
}
function Invoke-G([string]$Repo) {
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { $out = & git -C $Repo @args 2>$null } finally { $ErrorActionPreference = $saved }
    if ($LASTEXITCODE -ne 0) { throw "git $($args -join ' ') saiu $LASTEXITCODE em $Repo" }
    return $out
}
function Write-Text([string]$Path, [string]$Text) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    [IO.File]::WriteAllText($Path, $Text, (New-Object System.Text.UTF8Encoding($false)))
}
function Get-TagCommit([string]$Repo, [string]$Tag = 'publicado/9.9.9.0') {
    $saved = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { $o = & git -C $Repo rev-parse -q --verify "refs/tags/$Tag^{commit}" 2>$null } finally { $ErrorActionPreference = $saved }
    if ($LASTEXITCODE -ne 0) { return '' }
    return ([string]$o).Trim()
}

$base = Join-Path ([IO.Path]::GetTempPath()) "xbsx2-contrato-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
New-Item -ItemType Directory -Path $base | Out-Null

# Verificacao falsa: registra os argumentos em $env:FAKE_LOG e sai com $env:FAKE_PROB_EXIT.
$fakeProblems = @'
import os, sys
with open(os.environ["FAKE_LOG"], "a", encoding="utf-8") as f:
    f.write("problemas " + " ".join(sys.argv[1:]) + "\n")
print("resumo da verificacao falsa")
sys.exit(int(os.environ.get("FAKE_PROB_EXIT", "0")))
'@
$skills = Join-Path $base 'home\.claude\skills'
Write-Text (Join-Path $skills 'problemas-corrigidos\scripts\problemas_corrigidos.py') $fakeProblems
$noSkills = Join-Path $base 'sem-skills'
New-Item -ItemType Directory -Path $noSkills | Out-Null

# Repositorio: c1 (o commit do build) e c2 (commit de outra sessao durante o build). Origin --bare.
# Trabalho de outra sessao: pcsx2/a.cpp mudado e pcsx2/staged.cpp no indice.
function New-TestRepo([string]$Name, [switch]$WithScripts) {
    $repo = Join-Path $base $Name
    $origin = Join-Path $base "$Name-origin.git"
    Invoke-G $base init -q --bare $origin | Out-Null
    Invoke-G $base init -q $repo | Out-Null
    Invoke-G $repo config user.name teste | Out-Null
    Invoke-G $repo config user.email teste@example.invalid | Out-Null
    Invoke-G $repo config core.autocrlf false | Out-Null
    Invoke-G $repo remote add origin $origin | Out-Null
    Write-Text "$repo\.gitignore" "/AppPackages`n"
    Write-Text "$repo\pcsx2\a.cpp" "a`n"
    Write-Text "$repo\pcsx2\staged.cpp" "s`n"
    Write-Text "$repo\pcsx2-uwp\Package.appxmanifest" "<?xml version=`"1.0`" encoding=`"utf-8`"?>`n<Package><Identity Name=`"x`" Version=`"9.9.9.0`" /></Package>`n"
    if ($WithScripts) {
        foreach ($f in @('build-and-upload.ps1', 'publish-xbsx2.ps1', 'contrato-publicacao.ps1')) {
            Copy-Item -LiteralPath (Join-Path $repoRoot $f) -Destination (Join-Path $repo $f)
        }
        # Pacotes ja construidos (o -SkipBuild os le de AppPackages\) e a configuracao falsa do R2.
        $series = "$repo\AppPackages\pcsx2-uwp\pcsx2-uwp_9.9.9.0_Release AVX2_Test\pcsx2-uwp_9.9.9.0_x64_Release AVX2.msixbundle"
        $one = "$repo\AppPackages\pcsx2-uwp\pcsx2-uwp_9.9.9.0_Test\pcsx2-uwp_9.9.9.0_x64.msixbundle"
        Write-Text $series "pacote series $Name`n"
        Write-Text $one "pacote one $Name`n"
        Write-Text "$repo\r2-config.json" '{"accessKeyId":"falsa","secretAccessKey":"falsa","endpoint":"http://127.0.0.1:9","bucket":"teste","publicBaseUrl":"http://127.0.0.1:9"}'
        Write-Text "$repo\.git\info\exclude" "r2-config.json`ndist/`n"
    }
    Invoke-G $repo add -A | Out-Null
    Invoke-G $repo commit -q -m c1 | Out-Null
    $c1 = ([string](Invoke-G $repo rev-parse HEAD)).Trim()
    Write-Text "$repo\pcsx2\b.cpp" "b`n"
    Invoke-G $repo add -- pcsx2/b.cpp | Out-Null
    Invoke-G $repo commit -q -m c2 | Out-Null
    Write-Text "$repo\pcsx2\a.cpp" "a mudado`n"
    Write-Text "$repo\pcsx2\staged.cpp" "s mudado`n"
    Invoke-G $repo add -- pcsx2/staged.cpp | Out-Null
    $c2 = ([string](Invoke-G $repo rev-parse HEAD)).Trim()
    return [PSCustomObject]@{ Repo = $repo; Origin = $origin; C1 = $c1; C2 = $c2 }
}

function Invoke-Contract($R, [string]$Commit, [string]$Skills = $skills, [string]$ProbExit = '0') {
    $log = Join-Path $base "log-$([guid]::NewGuid().ToString('N').Substring(0, 6)).txt"
    $env:FAKE_LOG = $log; $env:FAKE_PROB_EXIT = $ProbExit
    $threw = $null
    $res = $null
    try {
        $res = Complete-PublishContract -RepoRoot $R.Repo -VersionName '9.9.9.0' -Commit $Commit -SkillsRoot $Skills 6>&1 |
            Where-Object { $_ -isnot [System.Management.Automation.InformationRecord] }
    } catch { $threw = $_.Exception.Message }
    $lines = if (Test-Path -LiteralPath $log) { @(Get-Content -LiteralPath $log) } else { @() }
    return [PSCustomObject]@{ Result = $res; Threw = $threw; Log = $lines }
}

# rclone falso: .cmd no PATH que chama um .ps1. Registra cada chamada em $env:FAKE_LOG; copyto guarda nome e
# tamanho do arquivo enviado; lsjson devolve o que foi enviado para aquela pasta.
$fakeBin = Join-Path $base 'bin'
Write-Text (Join-Path $fakeBin 'rclone.cmd') "@powershell -NoProfile -ExecutionPolicy Bypass -File `"%~dp0fake-rclone.ps1`" %*`r`n@exit /b %ERRORLEVEL%`r`n"
Write-Text (Join-Path $fakeBin 'fake-rclone.ps1') @'
$ErrorActionPreference = 'Stop'
$verb = $args[0]
$state = $env:FAKE_RCLONE_STATE
$entries = @()
# No 5.1 o ConvertFrom-Json devolve a lista como UM objeto: o ForEach-Object a desenrola.
if (Test-Path -LiteralPath $state) { $entries = @(Get-Content -LiteralPath $state -Raw | ConvertFrom-Json | ForEach-Object { $_ }) }
if ($verb -eq 'copyto') {
    $src = $args[1]; $dst = $args[2]
    Add-Content -LiteralPath $env:FAKE_LOG -Value "rclone copyto $dst" -Encoding UTF8
    $dir = $dst.Substring(0, $dst.LastIndexOf('/')); $name = $dst.Substring($dst.LastIndexOf('/') + 1)
    $entries = @($entries | Where-Object { -not ($_.Dir -eq $dir -and $_.Name -eq $name) })
    $entries += [PSCustomObject]@{ Dir = $dir; Name = $name; Size = (Get-Item -LiteralPath $src).Length; IsDir = $false }
    ConvertTo-Json -InputObject @($entries) -Depth 3 | Set-Content -LiteralPath $state -Encoding UTF8
    exit 0
}
if ($verb -eq 'lsjson') {
    $dir = $args[1]
    Add-Content -LiteralPath $env:FAKE_LOG -Value "rclone lsjson $dir" -Encoding UTF8
    $list = @($entries | Where-Object { $_.Dir -eq $dir } | ForEach-Object { [PSCustomObject]@{ Name = $_.Name; Size = $_.Size; IsDir = $false } })
    Write-Output (ConvertTo-Json -InputObject $list -Depth 3 -Compress)
    exit 0
}
exit 9
'@

function Invoke-Publisher($R, [string]$Script, [string[]]$ScriptArgs, [string]$ProbExit = '0') {
    $log = Join-Path $base "run-$([guid]::NewGuid().ToString('N').Substring(0, 6)).txt"
    $saved = @{}
    foreach ($n in @('FAKE_LOG', 'FAKE_PROB_EXIT', 'FAKE_RCLONE_STATE', 'USERPROFILE', 'PATH', 'CF_API_TOKEN', 'CF_ZONE_ID',
                     'R2_ACCESS_KEY_ID', 'R2_SECRET_ACCESS_KEY', 'R2_ENDPOINT', 'R2_BUCKET', 'R2_PUBLIC_URL')) {
        $saved[$n] = [Environment]::GetEnvironmentVariable($n)
    }
    try {
        $env:FAKE_LOG = $log; $env:FAKE_PROB_EXIT = $ProbExit
        $env:FAKE_RCLONE_STATE = Join-Path $base "rclone-$([guid]::NewGuid().ToString('N').Substring(0, 6)).json"
        $env:USERPROFILE = Join-Path $base 'home'
        $env:PATH = "$fakeBin;$($saved['PATH'])"
        foreach ($n in @('CF_API_TOKEN', 'CF_ZONE_ID', 'R2_ACCESS_KEY_ID', 'R2_SECRET_ACCESS_KEY', 'R2_ENDPOINT', 'R2_BUCKET', 'R2_PUBLIC_URL')) {
            [Environment]::SetEnvironmentVariable($n, $null)
        }
        $savedEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
        try {
            $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $R.Repo $Script) @ScriptArgs 2>&1
            $code = $LASTEXITCODE
        } finally { $ErrorActionPreference = $savedEap }
    } finally {
        foreach ($n in $saved.Keys) { [Environment]::SetEnvironmentVariable($n, $saved[$n]) }
    }
    $lines = if (Test-Path -LiteralPath $log) { @(Get-Content -LiteralPath $log) } else { @() }
    return [PSCustomObject]@{ Code = $code; Out = (@($out | ForEach-Object { [string]$_ }) -join "`n"); Log = $lines }
}

function Save-Record($R, [string]$Commit) {
    $files = @(Get-ChildItem -LiteralPath (Join-Path $R.Repo 'AppPackages\pcsx2-uwp') -Recurse -Filter '*.msixbundle' | ForEach-Object { $_.FullName })
    Save-PublishBuildRecord -RecordPath (Get-PublishRecordPath -RepoRoot $R.Repo) -Commit $Commit -Files $files
}
function Get-Index([string[]]$Log, [string]$Like) {
    for ($i = 0; $i -lt $Log.Count; $i++) { if ($Log[$i] -like $Like) { return $i } }
    return -1
}

try {
    # ---------------------------------------------------------------- parte 1: funcoes
    Write-Host '--- sucesso completo ---'
    $R = New-TestRepo 'sucesso'
    $x = Invoke-Contract $R $R.C1
    Assert-True 'nao lanca' ($null -eq $x.Threw) $x.Threw
    Assert-True 'tag no commit de antes do build (c1), nao no HEAD' ((Get-TagCommit $R.Repo) -eq $R.C1) "tag em $(Get-TagCommit $R.Repo), c1 $($R.C1)"
    Assert-True 'tag anotada' (([string](Invoke-G $R.Repo cat-file -t refs/tags/publicado/9.9.9.0)).Trim() -eq 'tag') ''
    $remota = [string](Invoke-G $R.Repo ls-remote --tags origin 'publicado/9.9.9.0')
    Assert-True 'tag enviada ao origin' ($remota -like '*refs/tags/publicado/9.9.9.0*') $remota
    Assert-True 'verificacao com --executar --gatilho xbsx2' (($x.Log -join "`n") -like '*problemas --executar --gatilho xbsx2*') ($x.Log -join ' | ')
    Assert-True 'resultado: tag enviada e verificacao ok' ($x.Result.TagPushed -and $x.Result.Problems -eq 'ok') ($x.Result | ConvertTo-Json -Compress)
    Assert-True 'nenhum commit novo' ((([string](Invoke-G $R.Repo rev-parse HEAD)).Trim()) -eq $R.C2) ''
    $status = @(Invoke-G $R.Repo status --porcelain)
    Assert-True 'trabalho de outra sessao intocado' (($status -contains ' M pcsx2/a.cpp') -and ($status -contains 'M  pcsx2/staged.cpp')) ($status -join ' | ')

    Write-Host '--- tag leve ja no mesmo commit ---'
    $R = New-TestRepo 'leve'
    Invoke-G $R.Repo tag publicado/9.9.9.0 $R.C1 | Out-Null
    $x = Invoke-Contract $R $R.C1
    Assert-True 'segue: tag leve fica no mesmo commit e a verificacao roda' (($null -eq $x.Threw) -and (Get-TagCommit $R.Repo) -eq $R.C1 -and ([string](Invoke-G $R.Repo cat-file -t refs/tags/publicado/9.9.9.0)).Trim() -eq 'commit' -and $x.Result.Problems -eq 'ok') "$($x.Threw)"

    Write-Host '--- tag noutro commit ---'
    $R = New-TestRepo 'outro'
    Invoke-G $R.Repo tag -a publicado/9.9.9.0 -m x $R.C2 | Out-Null
    $x = Invoke-Contract $R $R.C1
    Assert-True 'nao lanca e nao move a tag' (($null -eq $x.Threw) -and (Get-TagCommit $R.Repo) -eq $R.C2) "$($x.Threw)"
    Assert-True 'verificacao nao roda e nada vai ao origin' ($x.Log.Count -eq 0 -and $null -eq $x.Result.Tag -and $x.Result.Problems -eq 'pulado' -and -not ([string](Invoke-G $R.Repo ls-remote --tags origin))) ($x.Log -join ' | ')

    Write-Host '--- commit desconhecido ---'
    $R = New-TestRepo 'semcommit'
    $x = Invoke-Contract $R $null
    Assert-True 'sem tag e sem verificacao' (($null -eq $x.Threw) -and -not (Get-TagCommit $R.Repo) -and $x.Log.Count -eq 0) "$($x.Threw) $($x.Log -join ' | ')"

    Write-Host '--- skill ausente ---'
    $R = New-TestRepo 'semskills'
    $x = Invoke-Contract $R $R.C1 -Skills $noSkills
    Assert-True 'tag sai; verificacao vira aviso' (($null -eq $x.Threw) -and (Get-TagCommit $R.Repo) -eq $R.C1 -and $x.Result.Problems -eq 'aviso') "$($x.Threw)"

    Write-Host '--- verificacao falha ---'
    $R = New-TestRepo 'probfalha'
    $x = Invoke-Contract $R $R.C1 -ProbExit '3'
    Assert-True 'verificacao vira aviso, sem lancar' (($null -eq $x.Threw) -and $x.Result.Problems -eq 'aviso') "$($x.Threw)"

    Write-Host '--- push falha ---'
    $R = New-TestRepo 'semorigin'
    Remove-Item -LiteralPath $R.Origin -Recurse -Force
    $x = Invoke-Contract $R $R.C1
    Assert-True 'tag local fica, push vira aviso, verificacao roda' (($null -eq $x.Threw) -and (Get-TagCommit $R.Repo) -eq $R.C1 -and -not $x.Result.TagPushed -and $x.Result.Problems -eq 'ok') "$($x.Threw)"

    Write-Host '--- Get-GeneratorChanges (gerador do pipeline) ---'
    $antes = @{ 'docs/bugs/aberto/sujo/sujo.md' = ' M' }
    $depois = @{
        'docs/bugs/aberto/sujo/sujo.md'       = ' M'
        'docs/bugs/testado/b1/b1.md'          = ' D'
        'docs/bugs/no-ar/b1/b1.md'            = '??'
        'docs/bugs/testado/sujo/x.md'         = ' D'
        'docs/STATUS.md'                      = ' M'
    }
    $gc = Get-GeneratorChanges -Before $antes -After $depois
    Assert-True 'commita a demanda movida e o STATUS.md' ((@($gc.Take) -contains 'docs/bugs/testado/b1/b1.md') -and (@($gc.Take) -contains 'docs/bugs/no-ar/b1/b1.md') -and (@($gc.Take) -contains 'docs/STATUS.md')) ($gc.Take -join ', ')
    Assert-True 'demanda ja suja fica fora' ((@($gc.Skipped) -contains 'sujo') -and (@($gc.Take) -notcontains 'docs/bugs/testado/sujo/x.md')) ($gc.Skipped -join ', ')
    Assert-True 'lista o movimento' ($gc.Moved['b1'] -eq 'testado -> no-ar') ($gc.Moved | ConvertTo-Json -Compress)
    Assert-True 'skill ausente: gerador vira aviso, sem lancar' ($x.Result.Generator -eq 'aviso') ($x.Result | ConvertTo-Json -Compress)

    Write-Host '--- Get-PublishBuildCommit ---'
    $R = New-TestRepo 'buildcommit'
    Write-Text "$($R.Repo)\pcsx2-uwp\Package.appxmanifest" "bump`n"
    $bc = Get-PublishBuildCommit -RepoRoot $R.Repo
    Assert-True 'commit = HEAD completo' ($bc.Commit -eq $R.C2) "$($bc.Commit)"
    Assert-True 'lista o codigo sujo, sem o manifesto (bump)' ((@($bc.Dirty) -contains 'pcsx2/a.cpp') -and (@($bc.Dirty) -contains 'pcsx2/staged.cpp') -and (@($bc.Dirty) -notcontains 'pcsx2-uwp/Package.appxmanifest')) ($bc.Dirty -join ', ')
    Assert-True 'pasta que nao e a raiz: commit desconhecido' ($null -eq (Get-PublishBuildCommit -RepoRoot (Join-Path $R.Repo 'pcsx2')).Commit) ''

    Write-Host '--- registro do build ---'
    $rec = Join-Path $base 'reg\AppPackages\publicacao-commits.txt'
    $p1 = Join-Path $base 'reg\p1.msixbundle'; $p2 = Join-Path $base 'reg\p2.msixbundle'; $p3 = Join-Path $base 'reg\p3.msixbundle'
    Write-Text $p1 "um`n"; Write-Text $p2 "dois`n"; Write-Text $p3 "um`n"
    Assert-True 'sem registro: $null' ($null -eq (Read-PublishBuildRecord -RecordPath $rec -Files @($p1)).Commit) ''
    Save-PublishBuildRecord -RecordPath $rec -Commit $R.C1 -Files @($p1, $p2)
    Assert-True 'dois pacotes do mesmo commit' ((Read-PublishBuildRecord -RecordPath $rec -Files @($p1, $p2)).Commit -eq $R.C1) ''
    Assert-True 'copia com os mesmos bytes (dist\) acha o commit' ((Read-PublishBuildRecord -RecordPath $rec -Files @($p3)).Commit -eq $R.C1) ''
    Save-PublishBuildRecord -RecordPath $rec -Commit $R.C2 -Files @($p2)
    Assert-True 'pacotes de commits diferentes: $null' ($null -eq (Read-PublishBuildRecord -RecordPath $rec -Files @($p1, $p2)).Commit) ''
    Assert-True 'sha reconstruido troca a linha' ((Read-PublishBuildRecord -RecordPath $rec -Files @($p2)).Commit -eq $R.C2 -and @(Get-Content -LiteralPath $rec).Count -eq 2) ''
    Write-Text $p1 "trocado`n"
    Assert-True 'pacote trocado: $null' ($null -eq (Read-PublishBuildRecord -RecordPath $rec -Files @($p1)).Commit) ''

    # ---------------------------------------------------------------- parte 2: scripts inteiros
    Write-Host '--- build-and-upload.ps1 -SkipBuild ---'
    $R = New-TestRepo 'bau' -WithScripts
    Save-Record $R $R.C1
    $x = Invoke-Publisher $R 'build-and-upload.ps1' @('-SkipBuild')
    Assert-True 'sai 0' ($x.Code -eq 0) "codigo $($x.Code)`n$($x.Out)"
    Assert-True 'tag no commit do registro (c1), enviada' ((Get-TagCommit $R.Repo) -eq $R.C1 -and ([string](Invoke-G $R.Repo ls-remote --tags origin)) -like '*publicado/9.9.9.0*') $x.Out
    $iJson = Get-Index $x.Log 'rclone copyto */version.json'
    $iProb = Get-Index $x.Log 'problemas --executar --gatilho xbsx2*'
    Assert-True 'verificacao depois do version.json' ($iJson -ge 0 -and $iProb -gt $iJson) ($x.Log -join ' | ')

    Write-Host '--- build-and-upload.ps1 -DryRun ---'
    $R = New-TestRepo 'baudry' -WithScripts
    Save-Record $R $R.C1
    $x = Invoke-Publisher $R 'build-and-upload.ps1' @('-SkipBuild', '-DryRun')
    Assert-True 'sai 0, sem tag e sem verificacao' ($x.Code -eq 0 -and -not (Get-TagCommit $R.Repo) -and (Get-Index $x.Log 'problemas*') -lt 0) "codigo $($x.Code) $($x.Log -join ' | ')"

    Write-Host '--- build-and-upload.ps1 sem registro do build ---'
    $R = New-TestRepo 'bausemreg' -WithScripts
    $x = Invoke-Publisher $R 'build-and-upload.ps1' @('-SkipBuild')
    Assert-True 'publica (sai 0) sem tag e sem verificacao, com aviso' ($x.Code -eq 0 -and -not (Get-TagCommit $R.Repo) -and (Get-Index $x.Log 'problemas*') -lt 0 -and $x.Out -like '*-SkipBuild sem commit conhecido*') "codigo $($x.Code)`n$($x.Out)"

    Write-Host '--- build-and-upload.ps1 com a verificacao falhando ---'
    $R = New-TestRepo 'baufalha' -WithScripts
    Save-Record $R $R.C1
    $x = Invoke-Publisher $R 'build-and-upload.ps1' @('-SkipBuild') -ProbExit '3'
    Assert-True 'codigo de saida continua 0' ($x.Code -eq 0 -and (Get-TagCommit $R.Repo) -eq $R.C1 -and $x.Out -like '*AVISO: verificacao dos problemas conhecidos*') "codigo $($x.Code)`n$($x.Out)"

    Write-Host '--- publish-xbsx2.ps1 ---'
    $R = New-TestRepo 'pub' -WithScripts
    Save-Record $R $R.C1
    $x = Invoke-Publisher $R 'publish-xbsx2.ps1' @('-SkipBuild')
    Assert-True 'sem -Announce: sai 0, sem tag e sem verificacao' ($x.Code -eq 0 -and -not (Get-TagCommit $R.Repo) -and (Get-Index $x.Log 'problemas*') -lt 0) "codigo $($x.Code)`n$($x.Out)"
    $x = Invoke-Publisher $R 'publish-xbsx2.ps1' @('-SkipBuild', '-Announce')
    Assert-True 'com -Announce: sai 0' ($x.Code -eq 0) "codigo $($x.Code)`n$($x.Out)"
    $iJson = Get-Index $x.Log 'rclone copyto */version.json'
    $iProb = Get-Index $x.Log 'problemas --executar --gatilho xbsx2*'
    Assert-True 'com -Announce: tag em c1 e verificacao depois do version.json' ((Get-TagCommit $R.Repo) -eq $R.C1 -and $iJson -ge 0 -and $iProb -gt $iJson) ($x.Log -join ' | ')
} finally {
    Remove-Item Env:FAKE_LOG, Env:FAKE_PROB_EXIT -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $base -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host ""
Write-Host "Todos os $($script:passed) casos passaram." -ForegroundColor Green
exit 0
