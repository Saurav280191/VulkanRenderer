@echo off
set GLSLANG=C:\VulkanSDK\1.3.261.1\Bin\glslangValidator.exe

%GLSLANG% -V Basic.vert -o Basic.vert.spv
%GLSLANG% -V Basic.frag -o Basic.frag.spv

echo Shaders compiled.
pause
