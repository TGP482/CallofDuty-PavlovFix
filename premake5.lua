newoption {
    trigger     = "with-version",
    value       = "STRING",
    description = "Current version",
}

workspace "CODPavlovFix"
   configurations { "Release", "Debug" }
   architecture "x86"
   location "build"
   cppdialect "C++latest"
   kind "SharedLib"
   language "C++"
   targetdir "bin/%{cfg.buildcfg}"
   targetextension ".asi"
   buildoptions { "/dxifcInlineFunctions-" }

   -- rc.exe loses every /D from the first value that holds a space onwards, so the resource takes
   -- these from a generated header. C++ keeps getting them as defines.
   local rscStrings = {
      { "CompanyName",      "PavlovFix" },
      { "LegalCopyright",   "MIT license" },
      { "InternalName",     "PavlovFix" },
      { "ProductName",      "PavlovFix" },
      { "OriginalFilename", "PavlovFix.asi" },
      { "FileDescription",  "Call of Duty Pavlov Fix" },
      { "UpdateUrl",        "https://github.com/TGP482/CallofDuty-PavlovFix" },
   }

   -- tonumber strips the leading zero. RC reads 09 as octal and rejects it.
   local major = tonumber(os.date("%d"))
   local minor = tonumber(os.date("%m"))
   local build = tonumber(os.date("%Y"))
   local revision = tonumber(os.date("%H") .. os.date("%M"))

   if _OPTIONS["with-version"] then
      local t = {}
      for i in _OPTIONS["with-version"]:gmatch("([^.]+)") do
         t[#t + 1], _ = i:gsub("%D+", "")
      end
      while #t < 4 do t[#t + 1] = 0 end
      major    = math.min(tonumber(t[1]), 255)
      minor    = math.min(tonumber(t[2]), 255)
      build    = math.min(tonumber(t[3]), 65535)
      revision = math.min(tonumber(t[4]), 65535)
   end

   -- Local builds show DEV, CI releases use the actual version
   local nRelease = 1
   local szVersion = _OPTIONS["with-version"] and ("V" .. major) or ("V" .. nRelease .. " DEV")

   local githash = ""
   local f = io.popen("git rev-parse --short HEAD")
   if f then
      githash = f:read("*a"):gsub("%s+", "")
      f:close()
   end

   local productVersion = major .. "." .. minor .. "." .. build .. "." .. revision
   if githash ~= "" then
      productVersion = productVersion .. "-" .. githash
   end

   table.insert(rscStrings, { "FileVersion", major .. "." .. minor .. "." .. build })
   table.insert(rscStrings, { "ProductVersion", productVersion })
   table.insert(rscStrings, { "GitSHA1", githash })

   local rscNumbers = {
      { "FileVersion_MAJOR", major },
      { "FileVersion_MINOR", minor },
      { "FileVersion_BUILD", build },
      { "FileVersion_REVISION", revision },
   }

   local header = { "#pragma once" }
   for _, kv in ipairs(rscStrings) do
      defines { "rsc_" .. kv[1] .. "=\"" .. kv[2] .. "\"" }
      table.insert(header, "#undef rsc_" .. kv[1])
      table.insert(header, "#define rsc_" .. kv[1] .. " \"" .. kv[2] .. "\"")
   end
   for _, kv in ipairs(rscNumbers) do
      defines { "rsc_" .. kv[1] .. "=" .. kv[2] }
      table.insert(header, "#undef rsc_" .. kv[1])
      table.insert(header, "#define rsc_" .. kv[1] .. " " .. kv[2])
   end
   io.writefile("source/resources/VersionDefs.h", table.concat(header, "\n") .. "\n")

   defines { "rsc_GitSHA1W=L\"" .. githash .. "\"" }
   defines { "rsc_Version=\"" .. szVersion .. "\"" }
   defines { "rsc_VersionW=L\"" .. szVersion .. "\"" }

   defines { "_CRT_SECURE_NO_WARNINGS" }

   includedirs { "source" }
   includedirs { "source/includes" }
   files { "source/**.h", "source/**.hpp", "source/**.cpp", "source/**.hxx", "source/**.ixx" }
   files { "source/resources/Versioninfo.rc" }

   includedirs { "external/hooking" }
   includedirs { "external/injector/include" }
   includedirs { "external/injector/safetyhook/include" }
   includedirs { "external/injector/zydis" }
   includedirs { "external/inireader" }
   files { "external/hooking/Hooking.Patterns.h", "external/hooking/Hooking.Patterns.cpp" }
   -- Listed one by one rather than globbed. Wildcards over the submodules produced a project with
   -- no safetyhook or zydis sources in it at all, which compiles fine and only fails at link time
   -- once something actually calls safetyhook. Explicit paths are the form known to work here.
   files { "external/injector/safetyhook/include/safetyhook.hpp" }
   files {
      "external/injector/safetyhook/src/allocator.cpp",
      "external/injector/safetyhook/src/easy.cpp",
      "external/injector/safetyhook/src/inline_hook.cpp",
      "external/injector/safetyhook/src/mid_hook.cpp",
      "external/injector/safetyhook/src/os.windows.cpp",
      "external/injector/safetyhook/src/utility.cpp",
      "external/injector/safetyhook/src/vmt_hook.cpp",
   }
   files { "external/injector/zydis/Zydis.h", "external/injector/zydis/Zydis.c" }
   files { "data/plugins/*.ini" }

   characterset ("Unicode")

   pbcommands = {
      "for %%P in (\"!PFDIR!.\") do set \"PFDIR=%%~fP\"",
      -- Parentheses keep both SET commands inside the FOR loop body.
      "for %%S in (\"$(TargetPath)\") do (set \"PFSRC=%%~fS\" & set \"PFNAME=%%~nxS\")",
      "set \"PFDST=!PFDIR!\\!PFNAME!\"",
      -- No game install found, skip
      "if not exist \"!PFDIR!\\\" goto :PFDONE",
      "if /I \"!PFSRC!\"==\"!PFDST!\" goto :PFDONE",
      -- Loud on failure. The game holds the asi open while it runs, so the copy silently does
      -- nothing and the build still reports success, leaving the previous asi in place.
      "copy /y \"!PFSRC!\" \"!PFDST!\" >nul || (echo PavlovFix: could not replace \"!PFDST!\", close the game and build again & endlocal & exit /b 1)",
      ":PFDONE",
      "endlocal",
      "exit /b 0" }

   function setpaths (gamepath, exepath, pluginspath)
      pluginspath = pluginspath or "plugins/"
      if (gamepath) then
         -- Keep deployment variables local to this build step
         local cmdcopy = {
            "setlocal EnableExtensions EnableDelayedExpansion",
            "set \"PFDIR=" .. (gamepath .. pluginspath):gsub("([^/\\])$", "%1/") .. "\"",
         }
         for _, cmd in ipairs(pbcommands) do
            table.insert(cmdcopy, cmd)
         end
         postbuildcommands (cmdcopy)
         debugdir (gamepath)
         if (exepath) then
            debugcommand (gamepath .. exepath)
            dir, file = exepath:match'(.*/)(.*)'
            debugdir (gamepath .. (dir or ""))
         end
      end
      targetdir ("bin")
   end

   filter "configurations:Debug"
      defines { "DEBUG" }
      symbols "On"

   filter "configurations:Release"
      defines { "NDEBUG" }
      optimize "On"
      staticruntime "On"

project "PavlovFix"
   setpaths(os.getenv("CODDIR") or "C:/Program Files (x86)/Steam/steamapps/common/Call of Duty/", "CoDSP.exe", "plugins/")
