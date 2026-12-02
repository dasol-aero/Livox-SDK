/**
 * set_avia_ip
 *
 * Sets a static IP address on a Livox SDK1 LiDAR (Avia) and reboots it so that the new IP takes effect.
 * Netmask is 255.255.255.0 and gateway is x.x.x.1 of the new IP.
 *
 * Usage:
 *   set_avia_ip <new_ip> [broadcast_code]
 *
 *   new_ip           new static IP, e.g. 192.168.1.200
 *   broadcast_code   optional, needed only when more than one Avia is on the network
 *
 * Before running, power off any other device that uses the Avia's current IP and flush the ARP cache.
 * Built together with the SDK (cd build && cmake .. && make): build/sample_cc/set_avia_ip/set_avia_ip
 */

#include <arpa/inet.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <set>
#include <string>

#include "livox_sdk.h"

namespace {

const int kConnectTimeoutSec = 15;
const int kCommandTimeoutSec = 5;
const uint16_t kRebootDelayMs = 100;

std::mutex g_mutex;
std::condition_variable g_cv;

std::string g_target_code;              // broadcast code from the command line (empty: first Avia found)
std::set<std::string> g_seen_codes;     // devices already printed
bool g_added = false;                   // AddLidarToConnect has been called for the target
uint8_t g_handle = 0;
bool g_connected = false;

bool g_cmd_done = false;
livox_status g_cmd_status = kStatusFailure;
uint8_t g_cmd_ret_code = 0xFF;
GetDeviceIpModeResponse g_ip_info{};


std::string IpToString(uint32_t addr) {
  char buf[INET_ADDRSTRLEN] = {0};
  in_addr in{};
  in.s_addr = addr;
  inet_ntop(AF_INET, &in, buf, sizeof(buf));
  return std::string(buf);
}


void OnBroadcast(const BroadcastDeviceInfo *info) {
  if (info == nullptr) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_seen_codes.insert(info->broadcast_code).second) {
      printf("[set_avia_ip] found device: broadcast code %s, type %u, ip %s\n",
             info->broadcast_code, info->dev_type, info->ip);
    }
    if (g_added) {
      return;
    }
    bool is_target = g_target_code.empty() ? (info->dev_type == kDeviceTypeLidarAvia)
                                           : (g_target_code == info->broadcast_code);
    if (!is_target) {
      return;
    }
  }

  /** Called outside the lock: broadcast callbacks come from one SDK thread, and the handshake starts after this returns */
  uint8_t handle = 0;
  if (AddLidarToConnect(info->broadcast_code, &handle) != kStatusSuccess) {
    printf("[set_avia_ip] failed to add %s to connect\n", info->broadcast_code);
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_added = true;
  g_handle = handle;
  printf("[set_avia_ip] connecting to %s (ip %s)\n", info->broadcast_code, info->ip);
}


void OnDeviceState(const DeviceInfo *device, DeviceEvent type) {
  if (device == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_added || device->handle != g_handle) {
    return;
  }
  if (type == kEventConnect) {
    g_connected = true;
    printf("[set_avia_ip] connected: %s (ip %s)\n", device->broadcast_code, device->ip);
    g_cv.notify_all();
  } else if (type == kEventDisconnect) {
    g_connected = false;
  }
}


void OnCommand(livox_status status, uint8_t /*handle*/, uint8_t response, void * /*client_data*/) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_cmd_status = status;
  g_cmd_ret_code = response;
  g_cmd_done = true;
  g_cv.notify_all();
}


void OnIpInfo(livox_status status, uint8_t /*handle*/, GetDeviceIpModeResponse *response, void * /*client_data*/) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_cmd_status = status;
  g_cmd_ret_code = (response != nullptr) ? response->ret_code : 0xFF;
  if (response != nullptr) {
    g_ip_info = *response;
  }
  g_cmd_done = true;
  g_cv.notify_all();
}


/** Sends one command and waits for its callback; true only when the device answers with success. */
bool RunCommand(const char *name, const std::function<livox_status()> &send) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_cmd_done = false;
  }
  if (send() != kStatusSuccess) {
    printf("[set_avia_ip] failed to send command: %s\n", name);
    return false;
  }
  std::unique_lock<std::mutex> lock(g_mutex);
  if (!g_cv.wait_for(lock, std::chrono::seconds(kCommandTimeoutSec), [] { return g_cmd_done; })) {
    printf("[set_avia_ip] no response to command: %s\n", name);
    return false;
  }
  if (g_cmd_status != kStatusSuccess || g_cmd_ret_code != 0) {
    printf("[set_avia_ip] command failed: %s (status %d, ret_code %u)\n", name, g_cmd_status, g_cmd_ret_code);
    return false;
  }
  return true;
}


void PrintIpInfo(const char *title) {
  std::lock_guard<std::mutex> lock(g_mutex);
  printf("[set_avia_ip] %s: %s ip %s, netmask %s, gateway %s\n", title,
         (g_ip_info.ip_mode == 1) ? "static" : "dynamic",
         IpToString(g_ip_info.ip_addr).c_str(),
         IpToString(g_ip_info.net_mask).c_str(),
         IpToString(g_ip_info.gw_addr).c_str());
}

}  // namespace


int main(int argc, char **argv) {
  if (argc < 2 || argc > 3) {
    printf("usage: %s <new_ip> [broadcast_code]\n", argv[0]);
    printf("  e.g. %s 192.168.1.200\n", argv[0]);
    return 1;
  }

  in_addr new_ip{};
  if (inet_pton(AF_INET, argv[1], &new_ip) != 1) {
    printf("[set_avia_ip] invalid ip: %s\n", argv[1]);
    return 1;
  }
  if (argc == 3) {
    g_target_code = argv[2];
  }
  in_addr net_mask{};
  inet_pton(AF_INET, "255.255.255.0", &net_mask);
  in_addr gw_addr{};
  gw_addr.s_addr = (new_ip.s_addr & net_mask.s_addr) | htonl(1);

  DisableConsoleLogger();
  if (!Init()) {
    printf("[set_avia_ip] Livox SDK init failed\n");
    return 1;
  }
  SetBroadcastCallback(OnBroadcast);
  SetDeviceStateUpdateCallback(OnDeviceState);
  if (!Start()) {
    printf("[set_avia_ip] Livox SDK start failed\n");
    Uninit();
    return 1;
  }

  printf("[set_avia_ip] waiting for %s (up to %d s)\n",
         g_target_code.empty() ? "an Avia" : g_target_code.c_str(), kConnectTimeoutSec);
  {
    std::unique_lock<std::mutex> lock(g_mutex);
    if (!g_cv.wait_for(lock, std::chrono::seconds(kConnectTimeoutSec), [] { return g_connected; })) {
      printf("[set_avia_ip] no Avia connected: check the cable, the PC IP and IP conflicts\n");
      lock.unlock();
      Uninit();
      return 1;
    }
  }

  if (RunCommand("get ip", [] { return GetDeviceIpInformation(g_handle, OnIpInfo, nullptr); })) {
    PrintIpInfo("current setting");
  }

  SetStaticDeviceIpModeRequest req{};
  req.ip_addr = new_ip.s_addr;
  req.net_mask = net_mask.s_addr;
  req.gw_addr = gw_addr.s_addr;
  printf("[set_avia_ip] setting static ip %s, netmask %s, gateway %s\n", IpToString(req.ip_addr).c_str(),
         IpToString(req.net_mask).c_str(), IpToString(req.gw_addr).c_str());
  if (!RunCommand("set static ip", [&req] { return SetStaticIp(g_handle, &req, OnCommand, nullptr); })) {
    Uninit();
    return 1;
  }

  if (RunCommand("get ip", [] { return GetDeviceIpInformation(g_handle, OnIpInfo, nullptr); })) {
    PrintIpInfo("stored setting");
  }

  if (RunCommand("reboot", [] { return RebootDevice(g_handle, kRebootDelayMs, OnCommand, nullptr); })) {
    printf("[set_avia_ip] rebooting: the Avia comes back with ip %s in about 10 s\n", argv[1]);
  } else {
    printf("[set_avia_ip] reboot command failed: power-cycle the Avia to apply the new ip\n");
  }

  Uninit();
  return 0;
}
