#!/bin/bash
# Builds libmicroros.a (ROS 2 Jazzy) for swc1 in the micro-ROS build container.
#   uros/build_lib.sh          first run: fetches the sources (needs the network)
# Result: uros/lib/libmicroros.a and uros/lib/include. The sources stay in the docker volume
# "swc1_uros_ws"; "docker volume rm swc1_uros_ws" removes them.
set -e
cd "$(dirname "$0")"; TC=$(readlink -f ${TOOLCHAIN:-/opt/riscv32i})
mkdir -p lib
docker run --rm --name swc1_uros_build -v swc1_uros_ws:/ws -v "$PWD":/cfg -v "$TC":/opt/riscv32i:ro microros/base:jazzy bash -c '
    set -e
    source /opt/ros/jazzy/setup.bash; source /uros_ws/install/local_setup.bash
    unset RMW_IMPLEMENTATION     # the library build finds its only one, rmw_microxrcedds
    cd /ws
    if [ ! -f fetched ]; then
        rm -rf firmware; ln -sfn /uros_ws/install install; ln -sfn /uros_ws/src src
        apt-get update -qq; rosdep update --rosdistro jazzy >/dev/null
        ros2 run micro_ros_setup create_firmware_ws.sh generate_lib
        touch fetched
    fi
    # build_firmware.sh takes /opt/ros out of the search paths, so that no host package is used
    ros2 run micro_ros_setup build_firmware.sh /cfg/toolchain.cmake /cfg/colcon.meta
    rm -rf /cfg/lib/include; cp firmware/build/libmicroros.a /cfg/lib/; cp -r firmware/build/include /cfg/lib/
    chown -R '"$(id -u):$(id -g)"' /cfg/lib'
