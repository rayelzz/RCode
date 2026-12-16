package main

import (
	"encoding/json"
	"time"
)

// 读取后台实际使用的登录环境。管理页只显示驱动名称和可用性，不传账号、密钥和认证链接。
func agentStatus(dir, env string) (object, error) {
	c, e := connect(dir, "ssh:"+random(16), "", env, "")
	if e != nil {
		return nil, e
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(9 * time.Second))
	if e = c.send(resource(RK_AGENTS, 0, 0, "")); e != nil {
		return nil, e
	}
	type driver struct {
		ID, Name, URL                  string
		Available, Installed, Disabled bool
	}
	var agents []driver
	states := map[string]string{}
	names := map[string]string{}
	checking := 0
	for {
		m, e := c.next()
		if e != nil {
			if len(names) == 0 {
				return nil, e
			}
			break
		}
		if m.Kind == EV_RES && m.I1 == RK_AGENTS && len(m.Blob) > 0 && len(names) == 0 {
			if e = json.Unmarshal(m.Blob, &agents); e != nil {
				return nil, e
			}
			for _, a := range agents {
				if a.Disabled {
					continue
				}
				names[a.ID] = a.Name
				switch {
				case !a.Installed:
					states[a.ID] = "未找到"
				case !a.Available:
					states[a.ID] = "配置不完整"
				case (a.ID == "codex-cli" || a.ID == "claude-code") && a.URL == "":
					states[a.ID] = "登录状态待核对"
					checking++
					if e = c.send(action(msg{Kind: CMD_AGENT_AUTH, S1: a.ID}, random(16), "")); e != nil {
						return nil, e
					}
				default:
					states[a.ID] = "可用"
				}
			}
		}
		if m.Kind == EV_AGENT_AUTH && m.I1 >= YC_AUTH_OUT && states[m.S1] == "登录状态待核对" {
			checking--
			switch m.I1 {
			case YC_AUTH_OUT:
				states[m.S1] = "需登录"
			case YC_AUTH_IN:
				states[m.S1] = "已登录"
			case YC_AUTH_WAITING:
				states[m.S1] = "等待登录"
			default:
				states[m.S1] = "检查失败"
			}
		}
		if len(names) > 0 && checking == 0 {
			break
		}
	}
	list := []object{}
	for _, a := range agents {
		if state, ok := states[a.ID]; ok {
			list = append(list, object{"name": names[a.ID], "status": state})
		}
	}
	return object{"items": list}, nil
}
