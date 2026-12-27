# Build machine for the Linux version. It starts from Corum III's (corum3/recomp/linux: Ubuntu 22.04, glibc 2.35, compilers,
# the launcher's Dear ImGui, static SDL3 and stb_image, the AppImage runtime) and adds this game's libraries.
FROM corum3-linux
COPY dl /dl
COPY build-libs.sh /
RUN sh /build-libs.sh
