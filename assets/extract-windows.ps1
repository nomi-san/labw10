<#
Collects the Windows 10 images that labw10 needs: icons, theme images, symbols, mouse pointers and the pictures of the
desktop and the lock screen.

Run it on a Windows 10 PC. It only reads Windows files and writes to -Out. Nothing needs installing.
The files belong to Microsoft (or to whoever made your cursor set). Use them on your own machines and do not publish them.

    powershell -ExecutionPolicy Bypass -File extract-windows.ps1 [-Out <folder>] [-Raw] [-MyPointers] [-SegoeUI]

-MyPointers uses the mouse pointers set on this PC instead of the Windows 10 default ones.
-SegoeUI also copies the font Segoe UI. labw10 uses the open font Selawik unless you choose Segoe UI in its settings.
-Raw also saves every icon found, for browsing. Without it only the icons listed in icon-map.tsv are saved.
#>
param([string]$Out = "$PSScriptRoot\..\.local\extracted", [switch]$Raw, [switch]$MyPointers, [switch]$SegoeUI)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -eq 'Core') {   # the drawing libraries used here come with Windows PowerShell
	$a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath, '-Out', $Out); if ($Raw) { $a += '-Raw' }; if ($MyPointers) { $a += '-MyPointers' }; if ($SegoeUI) { $a += '-SegoeUI' }
	& powershell.exe @a; exit $LASTEXITCODE
}
Add-Type -AssemblyName System.Drawing
Add-Type -Path "$PSScriptRoot\Extract.cs" -ReferencedAssemblies System.Drawing, System.Core, System
[void](New-Item -ItemType Directory -Force $Out); $Out = (Resolve-Path $Out).Path
$S = "$env:windir\System32"; $R = "$env:windir\SystemResources"

# Since Windows 10 1903 most icons are in the .mun files. The DLL is the fallback for older builds.
$files = [ordered]@{}
foreach ($n in 'imageres.dll', 'shell32.dll', 'pnidui.dll', 'SndVolSSO.dll', 'stobject.dll', 'twinui.dll', 'netshell.dll', 'mmres.dll', 'ddores.dll', 'ExplorerFrame.dll', 'ActionCenter.dll', 'InputSwitch.dll', 'Taskmgr.exe', 'filemgmt.dll', 'batmeter.dll', 'notepad.exe', 'cmd.exe', 'mspaint.exe', 'calc.exe', 'control.exe', 'themecpl.dll', 'display.dll', 'fontext.dll', 'msxml3.dll') {
	$files[$n] = if (Test-Path "$R\$n.mun") { "$R\$n.mun" } else { "$S\$n" }
}
$files['explorer.exe'] = "$env:windir\explorer.exe"
$files['wordpad.exe'] = "$env:ProgramFiles\Windows NT\Accessories\wordpad.exe"
$files['PhotoViewer.dll'] = "$env:ProgramFiles\Windows Photo Viewer\PhotoViewer.dll"

if ($Raw) {
	foreach ($n in $files.Keys) { if (Test-Path $files[$n]) { '{0,-20} {1} icons' -f $n, [Res]::Icons($files[$n], "$Out\raw\icons\$n", $null) } }
	"explorer images      $([Res]::Images($files['explorer.exe'], 'IMAGE', "$Out\raw\explorer-images"))"
	"twinui images        $([Res]::Images($files['twinui.dll'], 'IMAGE', "$Out\raw\twinui-images"))"
}

# icons used by labw10: <target folder/name> <tab> <file> <tab> <icon group>
if (Test-Path "$PSScriptRoot\icon-map.tsv") {
	$map = Get-Content "$PSScriptRoot\icon-map.tsv" | Where-Object { $_ -and $_ -notmatch '^#' } | ForEach-Object { , ($_ -split "`t+") }
	$tmp = Join-Path ([IO.Path]::GetTempPath()) ("labw10-" + [guid]::NewGuid()); $done = 0; $missing = @()
	try {
		foreach ($g in ($map | Where-Object { $_[1] -ne 'symbol' } | Group-Object { $_[1] })) { $want = New-Object 'Collections.Generic.HashSet[string]'; $g.Group | ForEach-Object { [void]$want.Add($_[2]) }; [void][Res]::Icons($files[$g.Name], "$tmp\$($g.Name)", $want) }
		foreach ($m in $map) {
			if ($m[1] -eq 'symbol') { $code, $rgb = $m[2] -split ':'; $ctx, $name = $m[0] -split '/', 2; foreach ($size in 16, 20, 24, 32, 48) { $d = "$Out\icons\${size}x$size\$ctx"; [void](New-Item -ItemType Directory -Force $d); [Glyphs]::Tinted('Segoe MDL2 Assets', [Convert]::ToInt32($code, 16), [Convert]::ToInt32($rgb, 16), $size, "$d\$name.png") }; $done++; continue }
			$from = "$tmp\$($m[1])\$($m[2])"; if (!(Test-Path $from)) { $missing += "$($m[1]) $($m[2])"; continue }
			foreach ($png in Get-ChildItem $from -Filter *.png) { $size = $png.BaseName; $ctx, $name = $m[0] -split '/', 2; $d = "$Out\icons\${size}x$size\$ctx"; [void](New-Item -ItemType Directory -Force $d); Copy-Item $png.FullName "$d\$name.png" -Force }
			$done++
		}
	} finally { if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force } }
	# the icon of the app Snip & Sketch, if this PC has it
	$app = (Get-AppxPackage -Name Microsoft.ScreenSketch).InstallLocation
	if ($app) { foreach ($d in Get-ChildItem "$Out\icons" -Directory) { $z = ($d.Name -split 'x')[0]; $png = "$app\Assets\SnipSketchAppList.targetsize-$z.png"; if (Test-Path $png) { [void](New-Item -ItemType Directory -Force "$($d.FullName)\apps"); Copy-Item $png "$($d.FullName)\apps\labw10-snip.png" -Force } } }
	# the battery in the taskbar: nine levels, ten while it charges, and small signs that lie over them
	$row = New-Object string[] 44; 0..8 | ForEach-Object { $row[$_] = "battery-$_" }; 0..9 | ForEach-Object { $row[33 + $_] = "battery-charging-$_" }; $row[18] = 'battery-low'; $row[19] = 'battery-critical'; $row[43] = 'battery-saver'
	$rows = 353..356 | Where-Object { [Res]::Row($files['batmeter.dll'], $_, $row, "$Out\icons") }; "battery icons        $(@($rows).Count) sizes"
	$sizes = Get-ChildItem "$Out\icons" -Directory | ForEach-Object { [int]($_.Name -split 'x')[0] } | Sort-Object
	$dirs = foreach ($z in $sizes) { Get-ChildItem "$Out\icons\${z}x$z" -Directory | Where-Object Name -ne 'shell' | ForEach-Object { "${z}x$z/$($_.Name)" } }
	$ini = "[Icon Theme]`nName=labw10`nComment=Icons from this Windows PC`nInherits=breeze,Adwaita,hicolor`nDirectories=$($dirs -join ','),scalable/labw10`n`n[scalable/labw10]`nSize=16`nMinSize=8`nMaxSize=512`nType=Scalable`nContext=Actions`n"
	foreach ($d in $dirs) { $z = [int]($d -split 'x')[0]; $ini += "`n[$d]`nSize=$z`nContext=$((Get-Culture).TextInfo.ToTitleCase(($d -split '/')[1]))`nType=Fixed`n" }
	[IO.File]::WriteAllText("$Out\icons\index.theme", $ini)
	"mapped icons         $done, missing: $(if ($missing) { $missing -join '; ' } else { 'none' })"
}

# The theme images for 100% and for the larger scales that a screen of this PC uses right now. To get the others too, set a
# screen to 125%, 150%, 200% or 300% and run this again.
$classes = @('Button','ComboBox','Edit','Header','ListBox','ListView','Menu','Progress','Rebar','ScrollBar','Spin','Static','Status','Tab','TaskDialog','Toolbar','Tooltip','TrackBar','TreeView','Window','DWMWindow','Explorer::TreeView','Explorer::ListView','ItemsView::ListView','ItemsView::Header')
foreach ($dpi in 96, 120, 144, 192, 288) {
	$d = if ($dpi -eq 96) { "$Out\theme" } else { "$Out\theme\$dpi" }
	if ([Theme]::HasScale($dpi)) { 'theme at {0,3}%        {1}' -f ($dpi / 0.96), [Theme]::Dump($classes, $d, $dpi) }
	elseif (!(Test-Path "$d\Button.json")) { 'theme at {0,3}%        no screen of this PC uses this scale, so the 100% images will be enlarged' -f ($dpi / 0.96) }
}

$glyphs = [ordered]@{
	menu = 0xE700; search = 0xE721; settings = 0xE713; power = 0xE7E8; user = 0xE77B; document = 0xE8A5; picture = 0xE8B9; download = 0xE896; folder = 0xE8B7; explorer = 0xEC50
	'chevron-up' = 0xE70E; 'chevron-down' = 0xE70D; 'chevron-left' = 0xE76B; 'chevron-right' = 0xE76C; 'chevron-right-bold' = 0xE970; 'arrow-left' = 0xE72B; 'arrow-right' = 0xE72A; close = 0xE8BB; minimize = 0xE921; maximize = 0xE922; restore = 0xE923; cancel = 0xE711
	check = 0xE73E; accept = 0xE8FB; more = 0xE712; add = 0xE710; delete = 0xE74D; pin = 0xE718; unpin = 0xE77A; lock = 0xE72E; reveal = 0xE052; sleep = 0xE708; restart = 0xE777; signout = 0xF3B1; info = 0xE946; warning = 0xE7BA; error = 0xEA39; run = 0xE8A7; admin = 0xE7EF
	'wifi-0' = 0xE871; 'wifi-1' = 0xE872; 'wifi-2' = 0xE873; 'wifi-3' = 0xE874; 'wifi-4' = 0xE701; ethernet = 0xE839; bluetooth = 0xE702; brightness = 0xE706; 'brightness-low' = 0xEC8A; mouse = 0xE962; keyboard = 0xE765; phone = 0xE8EA; gamepad = 0xE7FC; computer = 0xE7F8; airplane = 0xE709; globe = 0xE774; 'no-network' = 0xEB55
	'volume-mute' = 0xE74F; 'volume-0' = 0xE992; 'volume-1' = 0xE993; 'volume-2' = 0xE994; 'volume-3' = 0xE995; speaker = 0xE7F5; headphones = 0xE7F6; microphone = 0xE720
	'action-center' = 0xE91C; 'action-center-new' = 0xE7E7; message = 0xE8BD; calendar = 0xE787; 'battery-unknown' = 0xE996; 'laptop-battery' = 0xEE63; leaf = 0xEC0A; lightning = 0xE945; 'night-light' = 0xF08C; saver = 0xEBC0; project = 0xEBC6; 'laptop-on' = 0xE7F7; 'monitor-on' = 0xE7F9; 'monitor-more' = 0xE7FA; 'monitor-off' = 0xE7FB
	# of the Settings app
	home = 0xE80F; system = 0xE770; personalization = 0xE771; update = 0xE895; display = 0xE7F4; background = 0xEB9F; colors = 0xE790; lockscreen = 0xEE3F; fonts = 0xE8D2; start = 0xECA5; taskbar = 0xE90E; activation = 0xE930; ease = 0xE776; effects = 0xE81E
	# of the sidebar in Start
	music = 0xEC4F; video = 0xE714; 'personal-folder' = 0xEC25; 'all-apps' = 0xE71D
	# of the list of system icons
	clock = 0xE121; notes = 0xEC42
	# of the snipping bar and Photo Viewer
	'snip-rectangle' = 0xF407; 'snip-freeform' = 0xF408; 'snip-window' = 0xF7ED; 'snip-close' = 0xEDAE; fit = 0xE9A6; minus = 0xE738; fullscreen = 0xE740; 'fullscreen-end' = 0xE73F; rotate = 0xE7AD; edit = 0xE70F
	undo = 0xE7A7; redo = 0xE7A6; pen = 0xE76D; highlighter = 0xE7E6; eraser = 0xE75C; crop = 0xE7A8; copy = 0xE8C8; save = 0xE74E
	clipboard = 0xE77F; pinned = 0xE840
}
0..9 | ForEach-Object { $glyphs["battery-$_"] = 0xE850 + $_ }; $glyphs['battery-10'] = 0xE83F
0..8 | ForEach-Object { $glyphs["battery-charging-$_"] = 0xE85A + $_ }; $glyphs['battery-charging-9'] = 0xE83E; $glyphs['battery-charging-10'] = 0xEA93
0..8 | ForEach-Object { $glyphs["battery-saver-$_"] = 0xE863 + $_ }; $glyphs['battery-saver-9'] = 0xEA94; $glyphs['battery-saver-10'] = 0xEA95
$sizes = 10, 12, 13, 14, 15, 16, 18, 20, 24, 25, 28, 30, 32, 36, 40, 45, 48, 60, 72, 96
foreach ($k in $glyphs.Keys) { [Glyphs]::Save('Segoe MDL2 Assets', $glyphs[$k], $k, $(if ($k -eq 'user') { $sizes + 100, 125, 150, 200 } elseif ($k -like 'battery-*') { $sizes + 64, 80, 128 } else { $sizes }), "$Out\glyphs") }
[Glyphs]::SaveFitted('Segoe UI Symbol', 0xE2F9, 'gear', $sizes, "$Out\glyphs", 0.75)
if ([Glyphs]::Add("$R\Windows.UI.SettingsAppThreshold\SystemSettings\Assets\Fonts\SetMDL2.ttf")) { [Glyphs]::Save('Settings MDL2 Assets', 0xEA6B, 'help', $sizes, "$Out\glyphs") }
else { [Glyphs]::Save('Segoe MDL2 Assets', 0xE897, 'help', $sizes, "$Out\glyphs") }
# the smiling clipboard of Win+V. Older builds of Windows do not have it.
if ([Glyphs]::Add("$env:windir\SystemApps\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\Assets\Fonts\AXPMDL2.ttf")) { [Glyphs]::Save('AXP MDL2 Assets', 0xF6DE, 'clipboard-smile', (80, 100, 125, 150, 200), "$Out\glyphs") }
"symbols              $($glyphs.Count + 3)"

# The "Windows Default" pointers, or with -MyPointers the ones this PC uses.
$names = [ordered]@{
	Arrow = 'default left_ptr arrow top_left_arrow context-menu copy alias dnd-copy dnd-link'
	Help = 'help question_arrow whats_this left_ptr_help d9ce0ab605698f320427677b458ad60b 5c6cd98b3f3ebcb1f9c7f1c204630408'
	AppStarting = 'progress left_ptr_watch half-busy 00000000000000020006000e7e9ffc3f 08e8e1c95fe2fc01f976f1e063a24ccd 3ecb610c1bf2410f44200f48c40d3599'
	Wait = 'wait watch'; Crosshair = 'crosshair cross tcross cross_reverse cell plus zoom-in zoom-out'; IBeam = 'text xterm ibeam vertical-text'; NWPen = 'pencil draft'
	No = 'not-allowed no-drop forbidden crossed_circle circle dnd-no-drop 03b6e0fcb3499374a867c041f52298f0'
	SizeNS = 'ns-resize n-resize s-resize size_ver sb_v_double_arrow v_double_arrow row-resize split_v top_side bottom_side 00008160000006810000408080010102 2870a09082c103050810ffdffffe0204'
	SizeWE = 'ew-resize e-resize w-resize size_hor sb_h_double_arrow h_double_arrow col-resize split_h left_side right_side 028006030e0e7ebffc7f7070c0600140 14fef782d02440884392942c11205230'
	SizeNWSE = 'nwse-resize nw-resize se-resize size_fdiag top_left_corner bottom_right_corner bd_double_arrow c7088f0f3e6c8088236ef8e1e3e70000'
	SizeNESW = 'nesw-resize ne-resize sw-resize size_bdiag top_right_corner bottom_left_corner fd_double_arrow fcf1c3c7cd4491d801f1e1c78f100000'
	SizeAll = 'move fleur size_all all-scroll dnd-move 4498f0e0c1937ffe01fd06f973665830 9081237383d90e509aa00f00170e968f'
	UpArrow = 'up-arrow center_ptr sb_up_arrow'
	Hand = 'pointer hand hand1 hand2 pointing_hand grab grabbing openhand closedhand e29285e634086352946a0e7090d73106 9d800788f1b08800ae810202380a0822'
}
$stock = @{ Arrow = 'aero_arrow.cur'; Help = 'aero_helpsel.cur'; AppStarting = 'aero_working.ani'; Wait = 'aero_busy.ani'; Crosshair = 'cross_r.cur'; IBeam = 'beam_r.cur'; NWPen = 'aero_pen.cur'; No = 'aero_unavail.cur'; SizeNS = 'aero_ns.cur'; SizeWE = 'aero_ew.cur'; SizeNWSE = 'aero_nwse.cur'; SizeNESW = 'aero_nesw.cur'; SizeAll = 'aero_move.cur'; UpArrow = 'aero_up.cur'; Hand = 'aero_link.cur' }
$reg = Get-Item 'HKCU:\Control Panel\Cursors'; $cd = "$Out\cursors\cursors"; [void](New-Item -ItemType Directory -Force $cd); $n = 0
foreach ($k in $names.Keys) {
	$f = if ($MyPointers) { [Environment]::ExpandEnvironmentVariables([string]$reg.GetValue($k)) }; if (!$f -or !(Test-Path $f)) { $f = "$env:windir\Cursors\$($stock[$k])" }
	if (Test-Path $f) { [void][Cursors]::Convert($f, @($names[$k] -split ' ' | ForEach-Object { "$cd\$_" })); $n++ } else { "  no pointer file for $k" }
}
[IO.File]::WriteAllText("$Out\cursors\index.theme", "[Icon Theme]`nName=labw10`nComment=Windows 10 pointers`n")
"pointers             $n of $($names.Count)"

if ($SegoeUI) {
	[void](New-Item -ItemType Directory -Force "$Out\fonts")
	$f = 'segoeui', 'segoeuib', 'segoeuii', 'segoeuiz', 'segoeuil', 'seguili', 'segoeuisl', 'seguisli', 'seguisb', 'seguisbi', 'seguibl', 'seguibli' | ForEach-Object { "$env:windir\Fonts\$_.ttf" } | Where-Object { Test-Path $_ }
	Copy-Item $f "$Out\fonts" -Force; "Segoe UI             $(@($f).Count) files"
}

$wall = "$env:windir\Web\4K\Wallpaper\Windows\img0_3840x2160.jpg", "$env:windir\Web\Wallpaper\Windows\img0.jpg" | Where-Object { Test-Path $_ } | Select-Object -First 1
if ($wall) { Copy-Item $wall "$Out\wallpaper.jpg" -Force; "wallpaper            $(Split-Path $wall -Leaf)" }
# The other pictures that Windows brings along, for the Background page
$more = Get-ChildItem "$env:windir\Web\Wallpaper\Theme*" -Recurse -Filter img*.jpg -ErrorAction SilentlyContinue
if ($more) { New-Item -ItemType Directory -Force "$Out\wallpapers" | Out-Null; $more | Copy-Item -Destination "$Out\wallpapers" -Force; "more wallpapers      $(@($more).Count)" }
$lock = "$env:windir\Web\Screen\img100.jpg" # Windows' own one. For another picture, set lock/wallpaper in the settings of labw10.
if (Test-Path $lock) { Copy-Item $lock "$Out\lockscreen.jpg" -Force; "lock screen          $(Split-Path $lock -Leaf)" }
# The picture that Windows Search shows in the search box today, if it has one cached
Remove-Item "$Out\search-highlight.svg" -ErrorAction SilentlyContinue
$pic = Get-ChildItem "$env:LOCALAPPDATA\Packages\Microsoft.Windows.Search_cw5n1h2txyewy\AC\INetCache" -Recurse -Filter *.svg -Force -ErrorAction SilentlyContinue |
	Sort-Object LastWriteTime -Descending | Where-Object { (Get-Content -LiteralPath $_.FullName -TotalCount 1) -match 'viewBox="0 0 240 120"' } | Select-Object -First 1
if ($pic) { Copy-Item -LiteralPath $pic.FullName "$Out\search-highlight.svg"; "search picture       $([math]::Round($pic.Length / 1KB)) KB" }
"done: $Out"
