#!/usr/bin/env python3
"""
Industrial Edge Gateway - Modbus TCP 测试客户端
用于验证网关的 Modbus TCP 服务端功能

依赖安装：pip3 install pymodbus
"""

import sys
import time
import argparse

try:
    from pymodbus.client import ModbusTcpClient
except ImportError:
    try:
        from pymodbus.client.sync import ModbusTcpClient
    except ImportError:
        print("错误：请先安装 pymodbus 库")
        print("  pip3 install pymodbus")
        sys.exit(1)


def read_sensor_data(client):
    """读取传感器数据（输入寄存器）"""
    print("\n--- 传感器数据（输入寄存器）---")
    
    # 读取温湿度 (地址 0x0000-0x000F)
    result = client.read_input_registers(address=0x0000, count=2)
    if not result.isError():
        temp = result.registers[0] / 10.0
        humi = result.registers[1] / 10.0
        print(f"  温度: {temp:.1f} °C")
        print(f"  湿度: {humi:.1f} %")
    else:
        print(f"  读取温湿度失败: {result}")
    
    # 读取压力 (地址 0x0010)
    result = client.read_input_registers(address=0x0010, count=1)
    if not result.isError():
        pressure = result.registers[0] / 10.0
        print(f"  压力: {pressure:.1f} kPa")
    else:
        print(f"  读取压力失败: {result}")


def read_holding_registers(client, start, count):
    """读取保持寄存器"""
    print(f"\n--- 保持寄存器 (0x{start:04X} - 0x{start+count-1:04X}) ---")
    result = client.read_holding_registers(address=start, count=count)
    if not result.isError():
        for i, val in enumerate(result.registers):
            if val != 0:  # 只显示非零值
                print(f"  [0x{start+i:04X}] = {val} (0x{val:04X})")
        if all(v == 0 for v in result.registers):
            print("  (所有寄存器值为 0)")
    else:
        print(f"  读取失败: {result}")


def write_test(client):
    """写入测试"""
    print("\n--- 写入测试 ---")
    
    # 写入单个寄存器
    result = client.write_register(address=0x0050, value=12345)
    if not result.isError():
        print("  写入 [0x0050] = 12345 成功")
    else:
        print(f"  写入失败: {result}")
    
    # 读回验证
    result = client.read_holding_registers(address=0x0050, count=1)
    if not result.isError():
        print(f"  读回 [0x0050] = {result.registers[0]}")
        if result.registers[0] == 12345:
            print("  验证通过！")
        else:
            print("  验证失败！")
    
    # 写入多个寄存器
    values = [100, 200, 300, 400, 500]
    result = client.write_registers(address=0x0060, values=values)
    if not result.isError():
        print(f"  写入 [0x0060-0x0064] = {values} 成功")
    else:
        print(f"  批量写入失败: {result}")


def continuous_read(client, interval=2):
    """持续读取模式"""
    print(f"\n持续读取模式 (间隔 {interval}s，按 Ctrl+C 停止)...")
    try:
        while True:
            read_sensor_data(client)
            # 读取RTU区域
            read_holding_registers(client, 0x0100, 16)
            print(f"\n  --- {time.strftime('%H:%M:%S')} ---")
            time.sleep(interval)
    except KeyboardInterrupt:
        print("\n已停止持续读取")


def main():
    parser = argparse.ArgumentParser(description="Edge Gateway Modbus TCP 测试客户端")
    parser.add_argument("-H", "--host", default="127.0.0.1", help="网关IP地址 (默认: 127.0.0.1)")
    parser.add_argument("-p", "--port", type=int, default=1502, help="网关端口 (默认: 1502)")
    parser.add_argument("-m", "--mode", choices=["once", "continuous", "write"], default="once",
                        help="测试模式: once(单次读取), continuous(持续读取), write(写入测试)")
    parser.add_argument("-i", "--interval", type=int, default=2, help="持续读取间隔秒数 (默认: 2)")
    args = parser.parse_args()

    print(f"连接到 Modbus TCP 服务器 {args.host}:{args.port} ...")
    client = ModbusTcpClient(args.host, port=args.port)
    
    if not client.connect():
        print(f"错误：无法连接到 {args.host}:{args.port}")
        print("请确认网关已启动")
        sys.exit(1)
    
    print("连接成功！")
    
    try:
        if args.mode == "once":
            read_sensor_data(client)
            read_holding_registers(client, 0x0000, 32)
            read_holding_registers(client, 0x0100, 16)
        elif args.mode == "continuous":
            continuous_read(client, args.interval)
        elif args.mode == "write":
            write_test(client)
    finally:
        client.close()
        print("\n连接已关闭")


if __name__ == "__main__":
    main()
