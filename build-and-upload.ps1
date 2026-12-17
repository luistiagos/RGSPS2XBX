<#
.SYNOPSIS
    (AI-assisted) Build UWP release + publicacao automatica do XBSX2 no Cloudflare R2 (historico + distribuicao + version.json).

.DESCRIPTION
    Passo a passo completo no padrao do C:\projects\Xenia-UWP\build-and-upload.ps1:

    1. BUILD UWP (MSBuild)
       - Xbox Series S|X: 'Release AVX2|x64'
       - Xbox One: 'Release|x64'
       - Copia os pacotes .msixbundle para dist\:
         - dist\xbsx2-series.msixbundle
         - dist\xbsx2.msixbundle (padrao Series)
         - dist\xbsx2-one.msixbundle
       - Calcula SHA-256 / MD5 e gera os sidecars .sha256

    2. UPLOAD PARA R2 (historico + distribuicao)
       - rgs/xbsx2/history/xbsx2-<variante>-<VersionName>.msixbundle (versionado)
       - rgs/xbsx2/xbsx2.msixbundle, xbsx2-series.msixbundle, xbsx2-one.msixbundle e .sha256
       - Verificacao pos-upload via rclone lsjson (presenca e tamanho exato)

    3. ANUNCIO (version.json) + PURGA CLOUDFLARE + VERIFICACAO PUBLICA
       - Gera dist\version.json
       - Envia para rgs/xbsx2/version.json
       - Logo depois: contrato de publicacao (contrato-publicacao.ps1): tag publicado/<VersionName> no commit
         de antes do build, enviada ao origin, e problemas_corrigidos.py do DSG. Falha ali so avisa.
       - Purga cache Cloudflare se CF_API_TOKEN e CF_ZONE_ID estiverem definidos
       - Valida version.json pela URL publica e exibe os links publicados

.PARAMETER Target
    Define qual variante compilar e publicar:
    - 'All'    (Padrao): constroi e publica Series e Xbox One.
    - 'Series': constroi e publica apenas Xbox Series S|X (Release AVX2).
    - 'One'   : constroi e publica apenas Xbox One (Release).

.PARAMETER SkipBuild
    Pula a compilacao MSBuild e usa os pacotes ja existentes em AppPackages\ ou dist\.

.PARAMETER SkipHistory
    Pula o arquivamento versionado em rgs/xbsx2/history/ no R2.

.PARAMETER VersionName
    Versao explicita (ex: 2.0.9.1). Se omitida, le de pcsx2-uwp\Package.appxmanifest.

.PARAMETER DryRun
    Executa verificacoes, prepara dist\ e exibe o version.json e links sem enviar nada ao R2.

.EXAMPLE
    .\build-and-upload.ps1

.EXAMPLE
    .\build-and-upload.ps1 -SkipBuild

.EXAMPLE
    .\build-and-upload.ps1 -SkipBuild -DryRun
#>

[CmdletBinding()]
param(
    [ValidateSet('All', 'Series', 'One')]
    [string]$Target = 'All',

    [switch]$SkipBuild,
    [switch]$SkipHistory,
    [string]$VersionName = "",
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"

# --- CONFIGURACOES --------------------------------------
$PROJECT_ROOT        = Split-Path -Parent $MyInvocation.MyCommand.Path
$DIST_DIR            = Join-Path $PROJECT_ROOT "dist"
$VCXPROJ_PATH        = Join-Path $PROJECT_ROOT "pcsx2-uwp\pcsx2-uwp.vcxproj"
$MANIFEST_PATH       = Join-Path $PROJECT_ROOT "pcsx2-uwp\Package.appxmanifest"
$KEY_PATH            = Join-Path $PROJECT_ROOT "pcsx2-uwp\pcsx2-uwp_TemporaryKey.pfx"
$ENV_FILE            = Join-Path $PROJECT_ROOT "build.properties"
$LOCAL_R2_CONFIG     = Join-Path $PROJECT_ROOT "r2-config.json"
$GODSEND_R2_CFG      = "D:\projects\GODSend\r2-config.json"

$R2_FOLDER           = "rgs/xbsx2"
$R2_HISTORY          = "rgs/xbsx2/history"
$DEFAULT_PUBLIC_BASE = "https://versions.digitalstoregames.com"

# --- HELPERS --------------------------------------------
function Print-Step {
    param([string]$Message, [string]$Color = "Cyan")
    Write-Host ""
    Write-Host "========================================" -ForegroundColor $Color
    Write-Host "  $Message" -ForegroundColor $Color
    Write-Host "========================================" -ForegroundColor $Color
}

function Write-Utf8NoBom {
    param(
        [string]$FilePath,
        [string]$Content
    )
    $utf8NoBom = [System.Text.UTF8Encoding]::new($false)
    [System.IO.File]::WriteAllText($FilePath, $Content, $utf8NoBom)
}

function Import-PropertiesFile {
    param(
        [string]$FilePath,
        [switch]$OnlyIfUnset
    )
    if (-not (Test-Path -LiteralPath $FilePath)) {
        return
    }
    Get-Content -LiteralPath $FilePath -Encoding UTF8 | ForEach-Object {
        if ($_ -match '^\s*([^#=]+)=(.*)\s*$') {
            $k = $matches[1].Trim()
            $v = $matches[2].Trim().Trim('"', "'")
            if ($OnlyIfUnset) {
                $existing = Get-Variable -Name $k -Scope Script -ErrorAction SilentlyContinue
                if (-not $existing -or [string]::IsNullOrWhiteSpace([string]$existing.Value)) {
                    Set-Variable -Name $k -Value $v -Scope Script
                }
            }
            else {
                Set-Variable -Name $k -Value $v -Scope Script
            }
        }
    }
}

function Get-ConfigValue {
    param(
        [string]$Name,
        [string]$Default = ""
    )
    $envVal = [Environment]::GetEnvironmentVariable($Name)
    if (-not [string]::IsNullOrWhiteSpace($envVal)) {
        return $envVal
    }
    $scriptVar = Get-Variable -Name $Name -Scope Script -ErrorAction SilentlyContinue
    if ($scriptVar -and -not [string]::IsNullOrWhiteSpace([string]$scriptVar.Value)) {
        return [string]$scriptVar.Value
    }
    return $Default
}

function Parse-RcloneLsJson {
    param($RawOutput)
    $text = if ($RawOutput -is [array]) { $RawOutput -join "`n" } else { [string]$RawOutput }
    if ([string]::IsNullOrWhiteSpace($text)) {
        return
    }
    $parsed = $text | ConvertFrom-Json
    foreach ($item in $parsed) {
        if ($null -ne $item) {
            $item
        }
    }
}

# Chaves do R2 apenas no ambiente do processo rclone, nunca na linha de comando.
function Invoke-R2Rclone {
    $exe = $args[0]
    $r2 = $args[1]
    $rcloneArgs = @($args | Select-Object -Skip 2)
    $herdadas = @(Get-ChildItem Env: | Where-Object { $_.Name -like 'RCLONE_*' } |
        ForEach-Object { [PSCustomObject]@{ Name = $_.Name; Value = $_.Value } })
    foreach ($v in $herdadas) { Remove-Item -LiteralPath "Env:$($v.Name)" }
    try {
        $env:RCLONE_S3_ACCESS_KEY_ID = $r2.accessKeyId
        $env:RCLONE_S3_SECRET_ACCESS_KEY = $r2.secretAccessKey
        & $exe @rcloneArgs
    }
    finally {
        Remove-Item -LiteralPath Env:RCLONE_S3_ACCESS_KEY_ID, Env:RCLONE_S3_SECRET_ACCESS_KEY -ErrorAction SilentlyContinue
        foreach ($v in $herdadas) { Set-Item -LiteralPath "Env:$($v.Name)" -Value $v.Value }
    }
}

function Find-Rclone {
    $cmd = Get-Command rclone -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $candidate = Get-ChildItem -Path "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Filter "rclone.exe" -Recurse -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
    if ($candidate) { return $candidate }

    throw "rclone.exe nao encontrado. Instale com: winget install Rclone.Rclone"
}

function Find-MSBuild {
    $candidates = @(
        "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe",
        "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\MSBuild\Current\Bin\MSBuild.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\amd64\MSBuild.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\MSBuild\Current\Bin\amd64\MSBuild.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\amd64\MSBuild.exe",
        "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe"
    )
    foreach ($path in $candidates) {
        if (Test-Path -LiteralPath $path) {
            return $path
        }
    }

    $vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $found = & $vswhere -all -products * -latest -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\amd64\MSBuild.exe | Select-Object -First 1
        if ($found -and (Test-Path -LiteralPath $found)) {
            return $found
        }
    }

    $cmd = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    throw "MSBuild.exe nao encontrado."
}

function Get-R2Config {
    $ak     = Get-ConfigValue "R2_ACCESS_KEY_ID"
    $sk     = Get-ConfigValue "R2_SECRET_ACCESS_KEY"
    $ep     = Get-ConfigValue "R2_ENDPOINT"
    $bucket = Get-ConfigValue "R2_BUCKET"
    $pubUrl = Get-ConfigValue "R2_PUBLIC_URL" $DEFAULT_PUBLIC_BASE

    if ($ak -and $sk -and $ep -and $bucket) {
        return [PSCustomObject]@{
            accessKeyId     = $ak
            secretAccessKey = $sk
            endpoint        = $ep
            bucket          = $bucket
            publicBaseUrl   = $pubUrl
            source          = "env/build.properties"
        }
    }
    if (Test-Path -LiteralPath $LOCAL_R2_CONFIG) {
        $c = Get-Content -LiteralPath $LOCAL_R2_CONFIG -Raw -Encoding UTF8 | ConvertFrom-Json
        if (-not $c.publicBaseUrl) { $c | Add-Member -NotePropertyName publicBaseUrl -NotePropertyValue $DEFAULT_PUBLIC_BASE -Force }
        $c | Add-Member -NotePropertyName source -NotePropertyValue $LOCAL_R2_CONFIG -Force
        return $c
    }
    if (Test-Path -LiteralPath $GODSEND_R2_CFG) {
        $c = Get-Content -LiteralPath $GODSEND_R2_CFG -Raw -Encoding UTF8 | ConvertFrom-Json
        if (-not $c.publicBaseUrl) { $c | Add-Member -NotePropertyName publicBaseUrl -NotePropertyValue $DEFAULT_PUBLIC_BASE -Force }
        $c | Add-Member -NotePropertyName source -NotePropertyValue $GODSEND_R2_CFG -Force
        return $c
    }
    throw "Credenciais R2 nao encontradas. Defina R2_* em build.properties ou crie r2-config.json."
}

function Get-PublishedManifest {
    param([string]$Url)
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        return Invoke-RestMethod -Uri "${Url}?t=$((Get-Date).Ticks)" -TimeoutSec 30 -Headers @{ 'Cache-Control' = 'no-cache' }
    }
    catch {
        Write-Host "  Aviso: nao foi possivel ler ${Url}: $($_.Exception.Message)" -ForegroundColor Yellow
        return $null
    }
}

function Purge-EdgeCache {
    param([string[]]$Urls)

    $cfToken = Get-ConfigValue "CF_API_TOKEN"
    $cfZone  = Get-ConfigValue "CF_ZONE_ID"

    if ([string]::IsNullOrWhiteSpace($cfToken) -or [string]::IsNullOrWhiteSpace($cfZone)) {
        Write-Host "Purga do cache: PULADA (defina CF_API_TOKEN e CF_ZONE_ID no build.properties para purga automatica)" -ForegroundColor Yellow
        return $false
    }

    Write-Host "Purgando cache de borda ($($Urls.Count) URL(s))..." -ForegroundColor Yellow
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    try {
        $purgeResp = Invoke-RestMethod -Method Post `
            -Uri "https://api.cloudflare.com/client/v4/zones/$cfZone/purge_cache" `
            -Headers @{ Authorization = "Bearer $cfToken" } `
            -ContentType 'application/json' `
            -Body (@{ files = $Urls } | ConvertTo-Json) `
            -TimeoutSec 60
        if (-not $purgeResp.success) {
            Write-Host "  Purga falhou: $($purgeResp.errors | ConvertTo-Json -Compress)" -ForegroundColor Yellow
            return $false
        }
        Write-Host "  OK: cache purgado" -ForegroundColor Green
        return $true
    }
    catch {
        Write-Host "  Aviso na purga do cache: $($_.Exception.Message)" -ForegroundColor Yellow
        return $false
    }
}

function Clear-UwpIntermediatePackaging {
    param([string]$ProjectRoot)
    $items = @(
        (Join-Path $ProjectRoot "bin\AppxManifest.xml"),
        (Join-Path $ProjectRoot "bin\ForBundle"),
        (Join-Path $ProjectRoot "bin\pcsx2-uwp.build.appxrecipe"),
        (Join-Path $ProjectRoot "pcsx2-uwp\BundleArtifacts")
    )
    foreach ($item in $items) {
        if (Test-Path -LiteralPath $item) {
            Remove-Item -LiteralPath $item -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    Get-ChildItem -Path (Join-Path $ProjectRoot "bin") -Filter "*.msix" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
    Get-ChildItem -Path (Join-Path $ProjectRoot "bin") -Filter "*.appx" -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
}

# Carregar build.properties se existir
Import-PropertiesFile -FilePath $ENV_FILE

if (-not $VersionName) {
    if (Test-Path -LiteralPath $MANIFEST_PATH) {
        $manifestXml = [xml](Get-Content -LiteralPath $MANIFEST_PATH -Raw -Encoding UTF8)
        $VersionName = $manifestXml.Package.Identity.Version
    }
    if (-not $VersionName) {
        $VersionName = "2.0.9.1"
    }
}

Write-Host "XBSX2 | Target: $Target | Versao: $VersionName | DryRun: $DryRun" -ForegroundColor Cyan

# --- COMMIT DO BUILD (contrato de publicacao) -----------
# Lido ANTES do build: a tag publicado/<versao> vai neste commit, sem commitar o bump. Commit de outra sessao
# feito durante o build nao esta no pacote. Com -SkipBuild o commit vem do registro do build (Resolve-PublishCommit).
# Demanda docs/manutencao/testado/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao/2026-12-17-publicadores-cumprem-o-contrato-de-publicacao.md.
. (Join-Path $PROJECT_ROOT "contrato-publicacao.ps1")
$publishCommit = $null
if (-not $SkipBuild) {
    $publishCommit = Show-PublishBuildCommit -RepoRoot $PROJECT_ROOT -VersionName $VersionName
}

# --- STEP 1: BUILD UWP ----------------------------------
$seriesBundle = Join-Path $PROJECT_ROOT "AppPackages\pcsx2-uwp\pcsx2-uwp_${VersionName}_Release AVX2_Test\pcsx2-uwp_${VersionName}_x64_Release AVX2.msixbundle"
$oneBundle    = Join-Path $PROJECT_ROOT "AppPackages\pcsx2-uwp\pcsx2-uwp_${VersionName}_Test\pcsx2-uwp_${VersionName}_x64.msixbundle"

if (-not $SkipBuild) {
    $msbuild = Find-MSBuild

    if ($Target -eq 'All' -or $Target -eq 'Series') {
        Print-Step "PASSO 1/4: Build Xbox Series S|X (Release AVX2|x64)"
        Clear-UwpIntermediatePackaging -ProjectRoot $PROJECT_ROOT
        & $msbuild $VCXPROJ_PATH "/p:SolutionDir=$PROJECT_ROOT\\" /p:Configuration="Release AVX2" /p:Platform=x64 /p:AppxPackageSigningEnabled=true "/p:PackageCertificateKeyFile=$KEY_PATH" /m
        if ($LASTEXITCODE -ne 0) { throw "Falha na compilacao Release AVX2 (exit code $LASTEXITCODE)" }
    }

    if ($Target -eq 'All' -or $Target -eq 'One') {
        Print-Step "PASSO 1/4: Build Xbox One (Release|x64)"
        Clear-UwpIntermediatePackaging -ProjectRoot $PROJECT_ROOT
        & $msbuild $VCXPROJ_PATH "/p:SolutionDir=$PROJECT_ROOT\\" /p:Configuration="Release" /p:Platform=x64 /p:AppxPackageSigningEnabled=true "/p:PackageCertificateKeyFile=$KEY_PATH" /m
        if ($LASTEXITCODE -ne 0) { throw "Falha na compilacao Release (exit code $LASTEXITCODE)" }
    }
}
else {
    Print-Step "PASSO 1/4: Build UWP (SKIPPED - usando pacotes existentes)"
}

# Preparar pacotes em dist\
New-Item -ItemType Directory -Force -Path $DIST_DIR | Out-Null
$itemsToPublish = @()

if ($Target -eq 'All' -or $Target -eq 'Series') {
    $srcSeries = if (Test-Path -LiteralPath $seriesBundle) { $seriesBundle } elseif ($SkipBuild -and (Test-Path -LiteralPath (Join-Path $DIST_DIR "xbsx2-series.msixbundle"))) { Join-Path $DIST_DIR "xbsx2-series.msixbundle" } else { "" }
    if (-not $srcSeries) {
        throw "Pacote Series nao encontrado em:`n  $seriesBundle"
    }

    $localSeries  = Join-Path $DIST_DIR "xbsx2-series.msixbundle"
    $localDefault = Join-Path $DIST_DIR "xbsx2.msixbundle"
    if ([System.IO.Path]::GetFullPath($srcSeries) -ne [System.IO.Path]::GetFullPath($localSeries)) {
        Copy-Item -LiteralPath $srcSeries -Destination $localSeries -Force
    }
    Copy-Item -LiteralPath $localSeries -Destination $localDefault -Force

    $itemsToPublish += @{
        Key          = "series"
        PlatformName = "Xbox Series S|X"
        Arch         = "x64-avx2"
        FileName     = "xbsx2-series.msixbundle"
        LocalPath    = $localSeries
        HistoryName  = "xbsx2-series-$VersionName.msixbundle"
    }
    $itemsToPublish += @{
        Key          = "default"
        PlatformName = "Xbox Series (Padrao)"
        Arch         = "x64-avx2"
        FileName     = "xbsx2.msixbundle"
        LocalPath    = $localDefault
        HistoryName  = "xbsx2-$VersionName.msixbundle"
    }
}

if ($Target -eq 'All' -or $Target -eq 'One') {
    $srcOne = if (Test-Path -LiteralPath $oneBundle) { $oneBundle } elseif ($SkipBuild -and (Test-Path -LiteralPath (Join-Path $DIST_DIR "xbsx2-one.msixbundle"))) { Join-Path $DIST_DIR "xbsx2-one.msixbundle" } else { "" }
    if (-not $srcOne) {
        throw "Pacote Xbox One nao encontrado em:`n  $oneBundle"
    }

    $localOne = Join-Path $DIST_DIR "xbsx2-one.msixbundle"
    if ([System.IO.Path]::GetFullPath($srcOne) -ne [System.IO.Path]::GetFullPath($localOne)) {
        Copy-Item -LiteralPath $srcOne -Destination $localOne -Force
    }

    $itemsToPublish += @{
        Key          = "one"
        PlatformName = "Xbox One (Fat/S/X)"
        Arch         = "x64-sse4"
        FileName     = "xbsx2-one.msixbundle"
        LocalPath    = $localOne
        HistoryName  = "xbsx2-one-$VersionName.msixbundle"
    }
}

# Build feito agora: registra o commit de cada pacote. -SkipBuild: le o commit do registro (ou fica sem tag).
$publishCommit = Resolve-PublishCommit -RepoRoot $PROJECT_ROOT -Files @($itemsToPublish | ForEach-Object { $_.LocalPath }) `
    -Built (-not $SkipBuild) -BuildCommit $publishCommit -VersionName $VersionName

# --- STEP 2: INTEGRIDADE E METADADOS --------------------
Print-Step "PASSO 2/4: Verificacao de Integridade e Metadados"

$publicBase = $DEFAULT_PUBLIC_BASE
$cfg = $null
if ($DryRun) {
    try {
        $cfg = Get-R2Config
        if ($cfg -and $cfg.publicBaseUrl) { $publicBase = $cfg.publicBaseUrl.TrimEnd('/') }
    }
    catch {
        $publicBase = $DEFAULT_PUBLIC_BASE
    }
}
else {
    $cfg = Get-R2Config
    foreach ($field in @('accessKeyId', 'secretAccessKey', 'endpoint', 'bucket')) {
        if (-not $cfg.$field) {
            throw "Config R2 faltando campo obrigatorio: $field"
        }
    }
    $publicBase = if ($cfg.publicBaseUrl) { $cfg.publicBaseUrl.TrimEnd('/') } else { $DEFAULT_PUBLIC_BASE }
}

$downloadsPayload = [ordered]@{}
foreach ($item in $itemsToPublish) {
    $fItem = Get-Item -LiteralPath $item.LocalPath
    $item.Size   = [long]$fItem.Length
    $item.Sha256 = (Get-FileHash -LiteralPath $item.LocalPath -Algorithm SHA256).Hash.ToLower()
    $item.Md5    = (Get-FileHash -LiteralPath $item.LocalPath -Algorithm MD5).Hash.ToLower()

    $shaFile = Join-Path $DIST_DIR "$($item.FileName).sha256"
    Write-Utf8NoBom -FilePath $shaFile -Content "$($item.Sha256)  $($item.FileName)`n"
    $item.Sha256File = $shaFile
    $item.PublicUrl  = "$publicBase/$R2_FOLDER/$($item.FileName)"

    Write-Host "  [$($item.PlatformName)] $($item.FileName)" -ForegroundColor Green
    Write-Host "    Tamanho: $($item.Size) bytes ($([math]::Round($item.Size / 1MB, 2)) MB)" -ForegroundColor White
    Write-Host "    SHA-256: $($item.Sha256)" -ForegroundColor White

    $downloadsPayload[$item.Key] = [ordered]@{
        name     = $item.FileName
        platform = $item.PlatformName
        arch     = $item.Arch
        url      = "$($item.PublicUrl)?v=$VersionName"
        sha256   = $item.Sha256
        size     = $item.Size
    }
}

$primaryItem = $itemsToPublish | Where-Object { $_.Key -eq 'default' } | Select-Object -First 1
if (-not $primaryItem) { $primaryItem = $itemsToPublish[0] }

$versionJsonUrl  = "$publicBase/$R2_FOLDER/version.json"
$versionJsonFile = Join-Path $DIST_DIR "version.json"
$versionPayload  = [ordered]@{
    product     = "XBSX2"
    version     = $VersionName
    versionName = $VersionName
    releaseDate = (Get-Date).ToUniversalTime().ToString("yyyy-MM-dd")
    channel     = "release"
    updatedAt   = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
    downloadUrl = "$($primaryItem.PublicUrl)?v=$VersionName"
    sha256      = $primaryItem.Sha256
    size        = $primaryItem.Size
    notes       = "XBSX2 v$VersionName"
    downloads   = $downloadsPayload
} | ConvertTo-Json -Depth 5

Write-Utf8NoBom -FilePath $versionJsonFile -Content "$versionPayload`n"
Write-Host "  OK: dist\version.json gerado" -ForegroundColor Green

# --- STEP 3: UPLOAD PARA R2 (HISTORICO + DISTRIBUICAO) --
Print-Step "PASSO 3/4: Upload para Cloudflare R2 ($R2_FOLDER)"

if (-not $DryRun) {
    $rclone = Find-Rclone
    $s3Flags = @(
        "--log-level=ERROR",
        "--s3-provider=Cloudflare",
        "--s3-endpoint=$($cfg.endpoint)",
        "--s3-no-check-bucket"
    )
    $bundleHeaders = @("--header-upload=Content-Type: application/vnd.ms-appx.bundle")
    $txtHeaders    = @("--header-upload=Content-Type: text/plain; charset=utf-8", "--header-upload=Cache-Control: max-age=300")
    $jsonHeaders   = @("--header-upload=Content-Type: application/json; charset=utf-8", "--header-upload=Cache-Control: max-age=300")

    $distDest    = ":s3:$($cfg.bucket)/$R2_FOLDER"
    $historyDest = ":s3:$($cfg.bucket)/$R2_HISTORY"
}

if (-not $SkipHistory) {
    if ($DryRun) {
        foreach ($item in $itemsToPublish) {
            Write-Host "  [DRY-RUN] historico R2: $R2_HISTORY/$($item.HistoryName)" -ForegroundColor Magenta
        }
    }
    else {
        Write-Host "Verificando historico em $R2_HISTORY ..." -ForegroundColor Yellow
        $lsOutput = Invoke-R2Rclone $rclone $cfg lsjson $historyDest @s3Flags --hash
        $lsCode = $LASTEXITCODE
        $existingHistory = @()
        if ($lsCode -eq 0) {
            $existingHistory = @(Parse-RcloneLsJson $lsOutput)
        }
        elseif ($lsCode -ne 3) {
            throw "rclone lsjson falhou em $historyDest (exit code $lsCode)"
        }

        foreach ($item in $itemsToPublish) {
            $histName = $item.HistoryName
            $clash = $existingHistory | Where-Object { -not $_.IsDir -and $_.Name -eq $histName } | Select-Object -First 1
            $skipHistUpload = $false
            if ($clash) {
                $remoteMd5 = if ($clash.Hashes -and $clash.Hashes.md5) { $clash.Hashes.md5.ToLower() } else { $null }
                if ($remoteMd5 -eq $item.Md5) {
                    Write-Host "  $histName ja existe no historico R2 com os mesmos bytes. Pulando." -ForegroundColor Green
                    $skipHistUpload = $true
                }
                else {
                    Write-Host "  $histName ja existe no historico R2 com bytes diferentes; sobrescrevendo." -ForegroundColor Yellow
                }
            }

            if (-not $skipHistUpload) {
                Write-Host "Enviando $histName -> $($cfg.bucket)/$R2_HISTORY ..." -ForegroundColor Yellow
                Invoke-R2Rclone $rclone $cfg copyto $item.LocalPath "$historyDest/$histName" @s3Flags @bundleHeaders --progress
                if ($LASTEXITCODE -ne 0) { throw "rclone copyto falhou para $histName" }
                Write-Host "  OK: $histName enviado para historico R2" -ForegroundColor Green
            }
        }
    }
}
else {
    Write-Host "  Historico R2 pulado (-SkipHistory)." -ForegroundColor Yellow
}

if ($DryRun) {
    foreach ($item in $itemsToPublish) {
        Write-Host "  [DRY-RUN] distribuicao R2: $R2_FOLDER/$($item.FileName)" -ForegroundColor Magenta
        Write-Host "  [DRY-RUN] sidecar R2:      $R2_FOLDER/$($item.FileName).sha256" -ForegroundColor Magenta
    }
}
else {
    foreach ($item in $itemsToPublish) {
        Write-Host "Enviando $($item.FileName) -> $($cfg.bucket)/$R2_FOLDER ..." -ForegroundColor Yellow
        Invoke-R2Rclone $rclone $cfg copyto $item.LocalPath "$distDest/$($item.FileName)" @s3Flags @bundleHeaders --progress
        if ($LASTEXITCODE -ne 0) { throw "rclone copyto falhou para $($item.FileName)" }

        Invoke-R2Rclone $rclone $cfg copyto $item.Sha256File "$distDest/$($item.FileName).sha256" @s3Flags @txtHeaders
        if ($LASTEXITCODE -ne 0) { throw "rclone copyto falhou para $($item.FileName).sha256" }
    }

    Write-Host "Verificando transferencias no R2..." -ForegroundColor Yellow
    $remoteRaw = Invoke-R2Rclone $rclone $cfg lsjson $distDest @s3Flags --hash
    if ($LASTEXITCODE -ne 0) { throw "rclone lsjson falhou em $distDest (exit code $LASTEXITCODE)" }
    $remoteEntries = @(Parse-RcloneLsJson $remoteRaw)

    foreach ($item in $itemsToPublish) {
        $live = $remoteEntries | Where-Object { -not $_.IsDir -and $_.Name -eq $item.FileName } | Select-Object -First 1
        if (-not $live) {
            throw "VERIFICACAO FALHOU: $($item.FileName) nao encontrado no R2."
        }
        if ([long]$live.Size -ne $item.Size) {
            throw "VERIFICACAO FALHOU: $($item.FileName) tamanho diferente (local: $($item.Size) bytes, remoto: $($live.Size) bytes)."
        }
        Write-Host "  OK: $($item.FileName) conferido no R2 ($($item.Size) bytes)" -ForegroundColor Green
    }
}

# --- STEP 4: ANUNCIO (version.json) + PURGA -------------
Print-Step "PASSO 4/4: Anuncio da versao (version.json)"

Write-Host "Conteudo do dist\version.json:" -ForegroundColor Yellow
Write-Host $versionPayload -ForegroundColor White
Write-Host ""

if ($DryRun) {
    Write-Host "  [DRY-RUN] version.json NAO publicado no R2." -ForegroundColor Magenta
}
else {
    Invoke-R2Rclone $rclone $cfg copyto $versionJsonFile "$distDest/version.json" @s3Flags @jsonHeaders
    if ($LASTEXITCODE -ne 0) { throw "rclone copyto falhou para version.json" }
    Write-Host "  OK: version.json publicado em $R2_FOLDER/version.json" -ForegroundColor Green

    # --- CONTRATO DE PUBLICACAO ---
    # Daqui em diante a versao esta no ar: o gancho roda AQUI, antes da purga e da conferencia publica.
    # Tag publicado/<versao> e problemas_corrigidos.py do DSG. Nunca lanca.
    Print-Step "CONTRATO DE PUBLICACAO: tag publicado/$VersionName e problemas conhecidos"
    $null = Complete-PublishContract -RepoRoot $PROJECT_ROOT -VersionName $VersionName -Commit $publishCommit
    $global:LASTEXITCODE = 0

    $purgeUrls = @($versionJsonUrl)
    foreach ($item in $itemsToPublish) {
        $purgeUrls += $item.PublicUrl
        $purgeUrls += "$($item.PublicUrl).sha256"
    }
    if (Purge-EdgeCache -Urls $purgeUrls) {
        Start-Sleep -Seconds 3
    }

    Write-Host "Verificando anuncio pela URL publica ($versionJsonUrl)..." -ForegroundColor Yellow
    $publicJson = Get-PublishedManifest -Url $versionJsonUrl
    if ($publicJson) {
        if ($publicJson.versionName -eq $VersionName -or $publicJson.version -eq $VersionName) {
            Write-Host "  OK: version.json publico anuncia a versao $VersionName" -ForegroundColor Green
        }
        else {
            Write-Host "  AVISO: version.json publico ainda anuncia '$($publicJson.versionName)' (propagacao de cache)." -ForegroundColor Yellow
        }
    }
}

# --- RESUMO ---------------------------------------------
Print-Step "RESUMO" "Green"

Write-Host "Versao: $VersionName" -ForegroundColor Green
Write-Host ""
Write-Host "Links publicados no R2:" -ForegroundColor Cyan
foreach ($item in $itemsToPublish) {
    Write-Host "  [$($item.PlatformName)]" -ForegroundColor Yellow
    Write-Host "    $($item.PublicUrl)" -ForegroundColor White
    Write-Host "    $($item.PublicUrl).sha256" -ForegroundColor Gray
    if (-not $SkipHistory) {
        Write-Host "    $publicBase/$R2_HISTORY/$($item.HistoryName) (historico)" -ForegroundColor DarkGray
    }
}
Write-Host "Anuncio (version.json):" -ForegroundColor Cyan
Write-Host "  $versionJsonUrl" -ForegroundColor White
Write-Host ""

if ($DryRun) {
    Write-Host "DRY-RUN concluido: nenhum arquivo foi enviado." -ForegroundColor Yellow
}
else {
    Write-Host "Todos os passos concluidos com sucesso!" -ForegroundColor Green
}
