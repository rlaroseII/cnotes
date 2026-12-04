---
site: HQ
---
# VLAN plan

The VLANs at HQ and what each is for. `cnotes table "VLAN plan" --xlsx vlans.xlsx` makes a sheet of each table below.

## VLANs

| VLAN | Name | Subnet | Gateway | Notes |
|-----:|------|--------|---------|-------|
| 10 | users | 10.20.0.0/24 | 10.20.0.1 | desks, wifi |
| 20 | voice | 10.20.1.0/24 | 10.20.1.1 | phones |
| 30 | printers | 10.20.2.0/24 | 10.20.2.1 | |
| 99 | management | 10.20.3.0/24 | 10.20.3.1 | switches, APs, r1 |

## Switch ports

| Switch | Port | VLAN | Connected to |
|--------|------|-----:|--------------|
| core-sw1 | Gi1/0/1 | 99 | r1 |
| core-sw1 | Gi1/0/2 | 10 | AP-lobby |
| core-sw1 | Gi1/0/24 | 30 | printer B12 |
