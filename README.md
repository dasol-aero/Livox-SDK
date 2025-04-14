`SENSOR` : `MID-70`, `AVIA`

`OS & ROS` : `Ubuntu 20 & ROS 1 Noetic`, `Ubuntu 22 & ROS 2 Humble`

`ROS 1 DRIVER` : `livox_ros_driver`

`ROS 2 DRIVER` : `livox_ros2_driver`

# Livox-SDK

Click to see the original [README.md](./README_ORIGINAL.md)

- **Build**

  ```bash
  # clone
  cd ~/
  git clone https://github.com/dasol-aero/Livox-SDK.git

  # make and install
  cd ~/Livox-SDK/build/
  cmake .. && make -j
  sudo make install

  # ldconfig
  sudo ldconfig
  ```
