```bash
# Livox-SDK (Avia)
cd ~/
git clone https://github.com/dasol-aero/Livox-SDK.git -b dasol/dsfusion
cd ~/Livox-SDK/build/
cmake ..
make -j$(nproc)
sudo make install
sudo ldconfig
```

```bash
# set_avia_ip: set a static IP on the Avia (power off any other device on the same IP first)
# usage: set_avia_ip <new_ip> [broadcast_code]
~/Livox-SDK/build/sample_cc/set_avia_ip/set_avia_ip 192.168.1.200
```
