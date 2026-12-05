#!/usr/bin/env python3
"""Visual Studio 2017 (v141_xp) のソリューションとプロジェクトを生成する。

  python3 tools/gen_vs2017.py

RadikoXP.sln と vs2017/*.vcxproj を作り直す。ソース ファイルを追加・削除したら実行する。
"""
import glob
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VS = os.path.join(ROOT, "vs2017")
GUID_APP = "8C32C549-EE90-4F95-8BBA-3B3E03033D6F"
GUID_FAAD = "AD14CA28-AF3E-4CA1-AFC8-BF1F09D6E19F"
GUID_MBED = "12F9AF6E-31B6-4BF5-8C0D-A8C7F4BA63EF"
GUID_VCXX = "8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942"   # Visual C++ プロジェクトの種類
FILTER_SRC = "992797D4-FFE2-45C6-A5EB-7B50D2458FC5"
FILTER_HDR = "4AA6D26D-2CD9-4DD8-8196-70E533FFA4BD"
FILTER_RES = "2AF212BD-64D7-4D67-B0D1-9F75559703DB"
CONFIGS = ["Debug", "Release"]

# XP を対象にする共通の定義 (src/common.h と同じ値)
XP_DEFS = "WIN32;_WIN32_WINNT=0x0501;WINVER=0x0501;_WIN32_IE=0x0600;NOMINMAX;_CRT_SECURE_NO_WARNINGS;_WINSOCK_DEPRECATED_NO_WARNINGS"


def rel(path):
    """vs2017 フォルダーから見た相対パス (Windows 区切り)。"""
    return os.path.relpath(path, VS).replace("/", "\\")


def write(path, text, bom=False):
    data = text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")
    with open(path, "wb") as f:
        f.write((b"\xef\xbb\xbf" if bom else b"") + data)


def header(guid, name, kind):
    cfgs = "".join(f"""    <ProjectConfiguration Include="{c}|Win32">
      <Configuration>{c}</Configuration>
      <Platform>Win32</Platform>
    </ProjectConfiguration>
""" for c in CONFIGS)
    props = "".join(f"""  <PropertyGroup Condition="'$(Configuration)|$(Platform)'=='{c}|Win32'" Label="Configuration">
    <ConfigurationType>{kind}</ConfigurationType>
    <UseDebugLibraries>{'true' if c == 'Debug' else 'false'}</UseDebugLibraries>
    <PlatformToolset>v141_xp</PlatformToolset>
    <CharacterSet>Unicode</CharacterSet>{'' if c == 'Debug' else '''
    <WholeProgramOptimization>false</WholeProgramOptimization>'''}
  </PropertyGroup>
""" for c in CONFIGS)
    return f"""<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="15.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
{cfgs}  </ItemGroup>
  <PropertyGroup Label="Globals">
    <VCProjectVersion>15.0</VCProjectVersion>
    <ProjectGuid>{{{guid}}}</ProjectGuid>
    <RootNamespace>{name}</RootNamespace>
    <ProjectName>{name}</ProjectName>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
{props}  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
  <ImportGroup Label="PropertySheets">
    <Import Project="$(UserRootDir)\\Microsoft.Cpp.$(Platform).user.props" Condition="exists('$(UserRootDir)\\Microsoft.Cpp.$(Platform).user.props')" Label="LocalAppDataPlatform" />
  </ImportGroup>
  <PropertyGroup>
    <OutDir>$(SolutionDir)bin\\$(Configuration)\\</OutDir>
    <IntDir>$(SolutionDir)obj\\$(ProjectName)\\$(Configuration)\\</IntDir>
  </PropertyGroup>
"""


def compile_settings(c, defs, includes, extra="", warn="Level3", lang=""):
    dbg = c == "Debug"
    return f"""      <PreprocessorDefinitions>{defs};{'_DEBUG' if dbg else 'NDEBUG'};%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <AdditionalIncludeDirectories>{includes};%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <WarningLevel>{warn}</WarningLevel>
      <Optimization>{'Disabled' if dbg else 'MaxSpeed'}</Optimization>
      <RuntimeLibrary>{'MultiThreadedDebug' if dbg else 'MultiThreaded'}</RuntimeLibrary>
      <DebugInformationFormat>ProgramDatabase</DebugInformationFormat>
      <EnableEnhancedInstructionSet>NoExtensions</EnableEnhancedInstructionSet>
      <MultiProcessorCompilation>true</MultiProcessorCompilation>
      <SDLCheck>false</SDLCheck>{lang}
      <AdditionalOptions>/utf-8 {extra}%(AdditionalOptions)</AdditionalOptions>
"""


def lib_project(guid, name, sources, defs, includes, disable=""):
    groups = "".join(f"""  <ItemDefinitionGroup Condition="'$(Configuration)|$(Platform)'=='{c}|Win32'">
    <ClCompile>
{compile_settings(c, defs, includes, warn='Level1', lang=chr(10) + '      <CompileAs>CompileAsC</CompileAs>' + chr(10) + '      <DisableSpecificWarnings>' + disable + '%(DisableSpecificWarnings)</DisableSpecificWarnings>')}    </ClCompile>
  </ItemDefinitionGroup>
""" for c in CONFIGS)
    items = "".join(f'    <ClCompile Include="{rel(s)}" />\n' for s in sources)
    return header(guid, name, "StaticLibrary") + groups + f"""  <ItemGroup>
{items}  </ItemGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />
</Project>
"""


def app_project(sources, headers, resources, extras):
    includes = ";".join([rel(os.path.join(ROOT, p)) for p in ["src", "third_party/faad2/include", "third_party/mbedtls/include"]])
    libs = "comctl32.lib;gdiplus.lib;ws2_32.lib;winmm.lib;advapi32.lib;ole32.lib;shell32.lib;user32.lib;gdi32.lib"
    groups = "".join(f"""  <ItemDefinitionGroup Condition="'$(Configuration)|$(Platform)'=='{c}|Win32'">
    <ClCompile>
{compile_settings(c, XP_DEFS + ';_WINDOWS', includes)}    </ClCompile>
    <ResourceCompile>
      <PreprocessorDefinitions>{XP_DEFS};%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <AdditionalIncludeDirectories>{rel(os.path.join(ROOT, 'res'))};{rel(os.path.join(ROOT, 'src'))};%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <Culture>0x0411</Culture>
    </ResourceCompile>
    <Link>
      <SubSystem>Windows</SubSystem>
      <MinimumRequiredVersion>5.01</MinimumRequiredVersion>
      <AdditionalDependencies>{libs};%(AdditionalDependencies)</AdditionalDependencies>
      <GenerateDebugInformation>true</GenerateDebugInformation>
      <GenerateManifest>false</GenerateManifest>{'' if c == 'Debug' else '''
      <EnableCOMDATFolding>true</EnableCOMDATFolding>
      <OptimizeReferences>true</OptimizeReferences>'''}
    </Link>
    <PostBuildEvent>
      <Command>copy /Y "$(ProjectDir){rel(os.path.join(ROOT, 'res', 'cacert.pem'))}" "$(OutDir)" &gt;NUL</Command>
      <Message>cacert.pem を出力フォルダーにコピーします</Message>
    </PostBuildEvent>
  </ItemDefinitionGroup>
""" for c in CONFIGS)
    cl = "".join(f'    <ClCompile Include="{rel(s)}" />\n' for s in sources)
    hd = "".join(f'    <ClInclude Include="{rel(s)}" />\n' for s in headers)
    rc = "".join(f'    <ResourceCompile Include="{rel(s)}" />\n' for s in resources)
    ex = "".join(f'    <None Include="{rel(s)}" />\n' for s in extras)
    return header(GUID_APP, "RadikoXP", "Application") + groups + f"""  <ItemGroup>
{cl}  </ItemGroup>
  <ItemGroup>
{hd}  </ItemGroup>
  <ItemGroup>
{rc}  </ItemGroup>
  <ItemGroup>
{ex}  </ItemGroup>
  <ItemGroup>
    <ProjectReference Include="faad2.vcxproj">
      <Project>{{{GUID_FAAD}}}</Project>
    </ProjectReference>
    <ProjectReference Include="mbedtls.vcxproj">
      <Project>{{{GUID_MBED}}}</Project>
    </ProjectReference>
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" />
</Project>
"""


def app_filters(sources, headers, resources, extras):
    def items(tag, files, flt):
        return "".join(f"""    <{tag} Include="{rel(s)}">
      <Filter>{flt}</Filter>
    </{tag}>
""" for s in files)
    return f"""<?xml version="1.0" encoding="utf-8"?>
<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup>
    <Filter Include="ソース ファイル">
      <UniqueIdentifier>{{{FILTER_SRC}}}</UniqueIdentifier>
    </Filter>
    <Filter Include="ヘッダー ファイル">
      <UniqueIdentifier>{{{FILTER_HDR}}}</UniqueIdentifier>
    </Filter>
    <Filter Include="リソース ファイル">
      <UniqueIdentifier>{{{FILTER_RES}}}</UniqueIdentifier>
    </Filter>
  </ItemGroup>
  <ItemGroup>
{items('ClCompile', sources, 'ソース ファイル')}  </ItemGroup>
  <ItemGroup>
{items('ClInclude', headers, 'ヘッダー ファイル')}  </ItemGroup>
  <ItemGroup>
{items('ResourceCompile', resources, 'リソース ファイル')}{items('None', extras, 'リソース ファイル')}  </ItemGroup>
</Project>
"""


def solution():
    projects = [("RadikoXP", "vs2017\\RadikoXP.vcxproj", GUID_APP), ("faad2", "vs2017\\faad2.vcxproj", GUID_FAAD),
                ("mbedtls", "vs2017\\mbedtls.vcxproj", GUID_MBED)]
    s = "\nMicrosoft Visual Studio Solution File, Format Version 12.00\n# Visual Studio 15\nVisualStudioVersion = 15.0.28307.1000\nMinimumVisualStudioVersion = 10.0.40219.1\n"
    for name, path, guid in projects:
        s += f'Project("{{{GUID_VCXX}}}") = "{name}", "{path}", "{{{guid}}}"\nEndProject\n'
    s += "Global\n\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\n"
    for c in CONFIGS:
        s += f"\t\t{c}|x86 = {c}|x86\n"
    s += "\tEndGlobalSection\n\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\n"
    for _, _, guid in projects:
        for c in CONFIGS:
            s += f"\t\t{{{guid}}}.{c}|x86.ActiveCfg = {c}|Win32\n\t\t{{{guid}}}.{c}|x86.Build.0 = {c}|Win32\n"
    s += "\tEndGlobalSection\n\tGlobalSection(SolutionProperties) = preSolution\n\t\tHideSolutionNode = FALSE\n\tEndGlobalSection\nEndGlobal\n"
    return s


def main():
    os.makedirs(VS, exist_ok=True)
    src = sorted(glob.glob(os.path.join(ROOT, "src", "*.cpp")))
    hdr = sorted(glob.glob(os.path.join(ROOT, "src", "*.h")))
    res = [os.path.join(ROOT, "res", "app.rc")]
    extras = [os.path.join(ROOT, "res", f) for f in ["app.manifest", "app.ico", "cacert.pem"]]
    write(os.path.join(VS, "RadikoXP.vcxproj"), app_project(src, hdr, res, extras), bom=True)
    write(os.path.join(VS, "RadikoXP.vcxproj.filters"), app_filters(src, hdr, res, extras), bom=True)
    faad = sorted(glob.glob(os.path.join(ROOT, "third_party/faad2/libfaad/*.c")))
    faad_inc = ";".join(rel(os.path.join(ROOT, p)) for p in ["third_party/faad2/include", "third_party/faad2/libfaad"])
    # C4244 などの型変換の警告は FAAD2 本体の性質なので抑止する
    write(os.path.join(VS, "faad2.vcxproj"), lib_project(GUID_FAAD, "faad2", faad, "WIN32;HAVE_CONFIG_H;_CRT_SECURE_NO_WARNINGS", faad_inc,
                                                         "4244;4305;4018;4146;4267;4554;4702;"), bom=True)
    mbed = sorted(glob.glob(os.path.join(ROOT, "third_party/mbedtls/library/*.c")))
    write(os.path.join(VS, "mbedtls.vcxproj"), lib_project(GUID_MBED, "mbedtls", mbed, XP_DEFS,
                                                           rel(os.path.join(ROOT, "third_party/mbedtls/include")), "4244;4267;"), bom=True)
    write(os.path.join(ROOT, "RadikoXP.sln"), solution(), bom=True)
    print("generated:", os.path.join(ROOT, "RadikoXP.sln"))


if __name__ == "__main__":
    main()
