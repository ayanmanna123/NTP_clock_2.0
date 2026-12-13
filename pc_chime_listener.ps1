param(
    [int]$Port = 4210
)

$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

# Prevent duplicate instances on the same UDP port
$createdNew = $false
$mutex = New-Object System.Threading.Mutex($true, 'Local\NTPClockChimeListener', [ref]$createdNew)
if (-not $createdNew) {
    exit 0
}

$script:activePopup = $null
$script:popupCloseTimer = $null

function Close-ActivePopup {
    if ($script:popupCloseTimer) {
        $script:popupCloseTimer.Stop()
        $script:popupCloseTimer.Dispose()
        $script:popupCloseTimer = $null
    }
    if ($script:activePopup) {
        if (-not $script:activePopup.IsDisposed) {
            $script:activePopup.Close()
            $script:activePopup.Dispose()
        }
        $script:activePopup = $null
    }
}

function New-RoundedRegion {
    param([int]$Width, [int]$Height, [int]$Radius)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $Radius * 2
    $path.AddArc(0, 0, $d, $d, 180, 90)
    $path.AddArc($Width - $d, 0, $d, $d, 270, 90)
    $path.AddArc($Width - $d, $Height - $d, $d, $d, 0, 90)
    $path.AddArc(0, $Height - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $region = New-Object System.Drawing.Region($path)
    $path.Dispose()
    return $region
}

function Show-ChimeNotification {
    param(
        [string]$Title,
        [string]$Message
    )

    Close-ActivePopup
    [System.Media.SystemSounds]::Asterisk.Play()

    $w = 340
    $h = 98
    $workArea = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea

    $form = New-Object System.Windows.Forms.Form
    $form.FormBorderStyle = [System.Windows.Forms.FormBorderStyle]::None
    $form.StartPosition = [System.Windows.Forms.FormStartPosition]::Manual
    $form.Size = New-Object System.Drawing.Size($w, $h)
    $form.Location = New-Object System.Drawing.Point(($workArea.Right - $w - 16), ($workArea.Bottom - $h - 16))
    $form.BackColor = [System.Drawing.Color]::FromArgb(17, 22, 34)
    $form.TopMost = $true
    $form.ShowInTaskbar = $false
    $form.Opacity = 0.96
    $form.Region = New-RoundedRegion -Width $w -Height $h -Radius 12

    $accentBar = New-Object System.Windows.Forms.Panel
    $accentBar.BackColor = [System.Drawing.Color]::FromArgb(0, 229, 255)
    $accentBar.Location = New-Object System.Drawing.Point(0, 0)
    $accentBar.Size = New-Object System.Drawing.Size($w, 3)

    $titleLabel = New-Object System.Windows.Forms.Label
    $titleLabel.Text = $Title
    $titleLabel.ForeColor = [System.Drawing.Color]::FromArgb(0, 229, 255)
    $titleLabel.Font = New-Object System.Drawing.Font('Segoe UI', 9.5, [System.Drawing.FontStyle]::Bold)
    $titleLabel.Location = New-Object System.Drawing.Point(16, 14)
    $titleLabel.Size = New-Object System.Drawing.Size(($w - 52), 20)

    $closeLabel = New-Object System.Windows.Forms.Label
    $closeLabel.Text = [char]0x00D7
    $closeLabel.ForeColor = [System.Drawing.Color]::FromArgb(148, 163, 184)
    $closeLabel.Font = New-Object System.Drawing.Font('Segoe UI', 12, [System.Drawing.FontStyle]::Bold)
    $closeLabel.TextAlign = [System.Drawing.ContentAlignment]::MiddleCenter
    $closeLabel.Location = New-Object System.Drawing.Point(($w - 34), 8)
    $closeLabel.Size = New-Object System.Drawing.Size(24, 24)
    $closeLabel.Cursor = [System.Windows.Forms.Cursors]::Hand

    $msgLabel = New-Object System.Windows.Forms.Label
    $msgLabel.Text = $Message
    $msgLabel.ForeColor = [System.Drawing.Color]::FromArgb(243, 244, 246)
    $msgLabel.Font = New-Object System.Drawing.Font('Segoe UI', 11.5, [System.Drawing.FontStyle]::Regular)
    $msgLabel.Location = New-Object System.Drawing.Point(16, 40)
    $msgLabel.Size = New-Object System.Drawing.Size(($w - 32), 44)

    $dismiss = { Close-ActivePopup }
    $form.Add_Click($dismiss)
    $accentBar.Add_Click($dismiss)
    $titleLabel.Add_Click($dismiss)
    $msgLabel.Add_Click($dismiss)
    $closeLabel.Add_Click($dismiss)

    $form.Controls.Add($accentBar)
    $form.Controls.Add($titleLabel)
    $form.Controls.Add($closeLabel)
    $form.Controls.Add($msgLabel)

    $script:activePopup = $form
    $form.Show()

    $closeTimer = New-Object System.Windows.Forms.Timer
    $closeTimer.Interval = 5000
    $closeTimer.Add_Tick({ Close-ActivePopup })
    $script:popupCloseTimer = $closeTimer
    $closeTimer.Start()
}

$udpClient = $null
try {
    $udpClient = New-Object System.Net.Sockets.UdpClient($Port)
    $udpClient.EnableBroadcast = $true
} catch {
    [System.Windows.Forms.MessageBox]::Show(
        "Could not listen on UDP port $Port.`n$($_.Exception.Message)",
        'NTP Clock Chime Listener',
        [System.Windows.Forms.MessageBoxButtons]::OK,
        [System.Windows.Forms.MessageBoxIcon]::Error
    ) | Out-Null
    $mutex.ReleaseMutex()
    $mutex.Dispose()
    exit 1
}

$notifyIcon = New-Object System.Windows.Forms.NotifyIcon
$notifyIcon.Icon = [System.Drawing.SystemIcons]::Information
$notifyIcon.Text = "NTP Clock Chime Listener (UDP $Port)"
$notifyIcon.Visible = $true

$contextMenu = New-Object System.Windows.Forms.ContextMenu
$testItem = New-Object System.Windows.Forms.MenuItem('Test Chime & Notification')
$exitItem = New-Object System.Windows.Forms.MenuItem('Exit')

$testItem.Add_Click({
    $nowStr = (Get-Date).ToString('h:mm tt')
    Show-ChimeNotification -Title 'NTP Clock - Test Chime' -Message "Local test alert at $nowStr"
})

$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 200

$exitItem.Add_Click({
    $timer.Stop()
    [System.Windows.Forms.Application]::Exit()
})

$contextMenu.MenuItems.Add($testItem) | Out-Null
$contextMenu.MenuItems.Add('-') | Out-Null
$contextMenu.MenuItems.Add($exitItem) | Out-Null
$notifyIcon.ContextMenu = $contextMenu

$remoteEndPoint = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)

$timer.Add_Tick({
    try {
        while ($udpClient.Available -gt 0) {
            $bytes = $udpClient.Receive([ref]$remoteEndPoint)
            $raw = [System.Text.Encoding]::UTF8.GetString($bytes).Trim()
            if ([string]::IsNullOrWhiteSpace($raw)) { continue }

            $title = 'NTP Clock - Hourly Chime'
            $body = $raw

            try {
                $data = $raw | ConvertFrom-Json
                if ($data.type -eq 'hourly_chime') {
                    if ($data.test -eq $true) {
                        $title = 'NTP Clock - Test Chime'
                    }
                    $label = if ($data.label) { $data.label } else { (Get-Date).ToString('h:00 tt') }
                    $time24 = if ($data.time24) { " ($($data.time24))" } else { '' }
                    $body = "It is now $label$time24"
                }
            } catch {
                # Keep raw payload as message body if non-JSON packet arrives
            }

            Show-ChimeNotification -Title $title -Message $body
        }
    } catch {
        # Ignore transient socket read errors
    }
})

$timer.Start()

try {
    [System.Windows.Forms.Application]::Run()
} finally {
    Close-ActivePopup
    $timer.Stop()
    $timer.Dispose()
    if ($udpClient) { $udpClient.Close() }
    $notifyIcon.Visible = $false
    $notifyIcon.Dispose()
    $mutex.ReleaseMutex()
    $mutex.Dispose()
}
