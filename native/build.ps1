param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$TemplatePath,
    [switch]$TemplateSmoke,
    [switch]$Analyze,
    [switch]$Tidy
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
if (!$TemplatePath) {
    $extensions = Join-Path $env:LOCALAPPDATA 'Microsoft\VisualStudio'
    $TemplatePath = Get-ChildItem -LiteralPath $extensions -Filter Plugin.vstemplate -Recurse |
        Where-Object { $_.DirectoryName -like '*\VCTemplate\DewesoftPluginName' } |
        Select-Object -First 1 -ExpandProperty DirectoryName
}
if (!$TemplatePath -or !(Test-Path -LiteralPath $TemplatePath -PathType Container)) {
    throw 'Install the Dewesoft Visual Studio Widget template or supply -TemplatePath.'
}
foreach ($name in 'DCOM_LIB_ROOT', 'MUI3_LIB_ROOT', 'COMMON_LIB_ROOT', 'DEWESOFT_EXE_X64') {
    $path = [Environment]::GetEnvironmentVariable($name)
    if (!$path -or !(Test-Path -LiteralPath $path -PathType Container)) {
        throw "Set $name to the installed Dewesoft directory."
    }
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -version '[17.0,18.0)' -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\Current\Bin\MSBuild.exe' |
    Select-Object -First 1
if (!$msbuild) { throw 'Visual Studio 2022 with MSBuild and the x64 C++ toolset is required.' }

$variant = if ($TemplateSmoke) { 'template-smoke' } elseif ($Analyze) { 'analysis' } elseif ($Tidy) { 'tidy' } else { 'widget' }
$stage = Join-Path $repo "build\native\$variant\$Configuration"
$null = New-Item -ItemType Directory -Force -Path $stage, (Join-Path $stage 'Generated')
$projectName = if ($TemplateSmoke) { 'PolarVectorTemplateSmoke' } else { 'PolarVector' }
if ($TemplateSmoke) {
    # Keep template smoke builds from sharing either the widget identity or one another's identity.
    $identity = @{
        TypeLibraryGuid = [guid]::NewGuid().ToString()
        ClassGuid = [guid]::NewGuid().ToString()
        ClassFrameGuid = [guid]::NewGuid().ToString()
        ClassContextGuid = [guid]::NewGuid().ToString()
        ClassSettingsFrameGuid = [guid]::NewGuid().ToString()
    }
} else {
    $identity = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'com-identity.json') -Raw | ConvertFrom-Json
}
$tokens = @{
    guid1 = $identity.TypeLibraryGuid
    guid2 = $identity.ClassGuid
    guid3 = $identity.ClassFrameGuid
    guid4 = $identity.ClassContextGuid
    guid5 = $identity.ClassSettingsFrameGuid
    projectname = $projectName
    safeprojectname = $projectName
    ext_TestProcessing = $projectName
    ext_DisplayName = if ($TemplateSmoke) { 'PolarVector Template Smoke Test' } else { 'PolarVector' }
    ext_Description = if ($TemplateSmoke) { 'Temporary widget template build validation' } else { 'Complex scalar polar vector' }
    ext_Vendor = 'PolarVector'
    ext_Copyright = 'PolarVector contributors'
    ext_PlatformToolset = 'v143'
    ext_MajorVersion = '0'
    ext_MinorVersion = '1'
    ext_ReleaseVersion = '0'
}
$adjustedWidgetProject = $false

# Expand the installed template locally, including its COM registration and resources.
foreach ($file in Get-ChildItem -LiteralPath $TemplatePath -File -Recurse) {
    $relative = $file.FullName.Substring($TemplatePath.Length).TrimStart('\', '/')
    if ($relative -match '^(generated[\\/]|\.editorconfig$)' -or $file.Extension -eq '.vstemplate') { continue }
    $destination = Join-Path $stage ($relative.Replace('DewesoftPluginName', $projectName))
    $null = New-Item -ItemType Directory -Force -Path (Split-Path $destination)
    if ($file.Extension -eq '.png') {
        Copy-Item -LiteralPath $file.FullName -Destination $destination -Force
        continue
    }
    $content = [IO.File]::ReadAllText($file.FullName)
    foreach ($token in $tokens.Keys) { $content = $content.Replace(('$' + $token + '$'), $tokens[$token]) }
    if ($file.Extension -eq '.vcxproj') {
        $content = $content -replace '</Project>$', @'
  <ItemDefinitionGroup>
    <ClCompile><LanguageStandard>stdcpp17</LanguageStandard></ClCompile>
  </ItemDefinitionGroup>
</Project>
'@
        if (!$TemplateSmoke -and $file.Name -eq 'DewesoftPluginName.vcxproj') {
            $content = $content.Replace('<ClCompile Include="plugin.cpp" />',
                '<ClCompile Include="plugin.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><WarningLevel>Level4</WarningLevel><TreatWarningAsError>true</TreatWarningAsError><DisableSpecificWarnings>4996;%(DisableSpecificWarnings)</DisableSpecificWarnings></ClCompile>')
            $templateOutput = '<OutDir>$(DEWESOFT_EXE_X64)\Addons64\PolarVector\</OutDir>'
            if (!$content.Contains($templateOutput)) {
                throw 'The staged project output path differs from the installed Dewesoft widget template.'
            }
            $content = $content.Replace($templateOutput, '<OutDir>$(ProjectDir)bin\</OutDir>')
            $adjustedWidgetProject = $true
        }
    }
    if (!(Test-Path -LiteralPath $destination) -or [IO.File]::ReadAllText($destination) -cne $content) {
        [IO.File]::WriteAllText($destination, $content)
    }
}
if (!$TemplateSmoke) {
    if (!$adjustedWidgetProject) { throw 'The installed template did not provide the expected widget project.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin.h'), (Join-Path $PSScriptRoot 'plugin.cpp'),
        (Join-Path $repo 'core\polar_vector.hpp') -Destination $stage -Force

    if ($variant -eq 'widget') {
        $debugArguments = "/enableplugin:{$($identity.ClassGuid)}"
        $userProject = @'
<?xml version="1.0" encoding="utf-8"?>
<Project ToolsVersion="Current" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <PropertyGroup Condition="'$(Configuration)|$(Platform)'=='Debug|x64'">
    <LocalDebuggerWorkingDirectory>__WORKING_DIRECTORY__</LocalDebuggerWorkingDirectory>
    <LocalDebuggerCommandArguments>__COMMAND_ARGUMENTS__</LocalDebuggerCommandArguments>
    <LocalDebuggerDebuggerType>NativeOnly</LocalDebuggerDebuggerType>
  </PropertyGroup>
</Project>
'@
        $userProject = $userProject.Replace('__WORKING_DIRECTORY__',
            [Security.SecurityElement]::Escape($env:DEWESOFT_EXE_X64))
        $userProject = $userProject.Replace('__COMMAND_ARGUMENTS__',
            [Security.SecurityElement]::Escape($debugArguments))
        $userProjectFile = Join-Path $stage "$projectName.vcxproj.user"
        if (!(Test-Path -LiteralPath $userProjectFile) -or [IO.File]::ReadAllText($userProjectFile) -cne $userProject) {
            [IO.File]::WriteAllText($userProjectFile, $userProject)
        }
    }
}
$project = Join-Path $stage "$projectName.vcxproj"
$output = Join-Path $stage 'bin'
$arguments = @('/m:1', '/nr:false', '/nologo', "/p:Configuration=$Configuration", '/p:Platform=x64',
    '/p:WindowsTargetPlatformVersion=10.0', "/p:OutDir=$output\")
if ($Analyze) { $arguments += '/p:RunCodeAnalysis=true' }
& $msbuild $project @arguments
if ($LASTEXITCODE) { throw "MSBuild failed with exit code $LASTEXITCODE." }
if ($Tidy) {
    & $msbuild $project @arguments /t:ClangTidy '/p:ClangTidyChecks=clang-analyzer-*%2Cbugprone-*%2Cperformance-*%2Cportability-*'
    if ($LASTEXITCODE) { throw "Clang-Tidy failed with exit code $LASTEXITCODE." }
}
