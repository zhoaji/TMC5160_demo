param(
    [int]$Port = 8080
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Open-WebSerialBrowser([string]$Url) {
    $candidates = @(
        "$env:ProgramFiles\Google\Chrome\Application\chrome.exe",
        "${env:ProgramFiles(x86)}\Google\Chrome\Application\chrome.exe",
        "$env:LocalAppData\Google\Chrome\Application\chrome.exe",
        "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
        "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe"
    )
    foreach ($exe in $candidates) {
        if (Test-Path $exe) {
            Start-Process -FilePath $exe -ArgumentList $Url
            return
        }
    }
    Start-Process $Url
}

function Test-PortListening([int]$TestPort) {
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $iar = $client.BeginConnect("127.0.0.1", $TestPort, $null, $null)
        $ok = $iar.AsyncWaitHandle.WaitOne(200, $false)
        if ($ok -and $client.Connected) {
            return $true
        }
        return $false
    } catch {
        return $false
    } finally {
        $client.Close()
    }
}

# If our web debugger is already running on $Port, just open the browser directly!
if (Test-PortListening $Port) {
    try {
        $resp = Invoke-WebRequest -Uri "http://localhost:$Port/index.html" -UseBasicParsing -TimeoutSec 1
        if ($resp.Content -match "MOTODRIVE") {
            Write-Host "检测到 MOTODRIVE 3D 调试服务已在端口 $Port 运行，正在直接打开浏览器..." -ForegroundColor Green
            Open-WebSerialBrowser "http://localhost:$Port"
            Start-Sleep -Seconds 1
            exit 0
        }
    } catch {
        # Port occupied by another service; find next free port
    }
    for ($p = $Port + 1; $p -le $Port + 15; $p++) {
        if (-not (Test-PortListening $p)) {
            $Port = $p
            break
        }
    }
}

# Locate Python (system Python or ESP-IDF Python environment)
$pythonCmd = Get-Command python -ErrorAction SilentlyContinue
if ($pythonCmd) {
    $pythonExe = $pythonCmd.Source
} else {
    $idfPyList = Get-ChildItem "$env:USERPROFILE\.espressif\python_env\*\Scripts\python.exe" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending
    if ($idfPyList) {
        $pythonExe = $idfPyList[0].FullName
    } else {
        Write-Host "错误：未找到 Python 环境，请检查 Python 或 ESP-IDF 安装。" -ForegroundColor Red
        exit 1
    }
}

$url = "http://localhost:$Port"
Write-Host "==========================================================" -ForegroundColor DarkCyan
Write-Host "  MOTODRIVE · 步进电机 3D 调试平台已启动 (支持 28~86 电机)" -ForegroundColor Cyan
Write-Host "  访问地址 : $url" -ForegroundColor Green
Write-Host "  提示     : 请保持本窗口开启；关闭窗口即可停止网页服务。" -ForegroundColor Gray
Write-Host "==========================================================" -ForegroundColor DarkCyan

Open-WebSerialBrowser $url
& $pythonExe -m http.server $Port --bind 127.0.0.1
