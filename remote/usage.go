// 用量沿用桌面的统计资源。网页只能选择时间、维度和筛选值，授权范围取配对信息。
package main

import (
	"encoding/json"
	"fmt"
	"strings"
)

type usageQuery struct {
	Range, Group, Model, Source, Provider, Project string
	From, To                                       int64
}

func (q usageQuery) key(project int64) (string, error) {
	switch q.Group {
	case "model", "src", "provider", "project":
	default:
		return "", invalid
	}
	switch q.Range {
	case "day", "week", "month", "year":
	case "custom":
		if q.From <= 0 || q.To <= q.From || q.To > 4102444800 || q.To-q.From > 10*366*86400 {
			return "", invalid
		}
	default:
		return "", invalid
	}
	key := fmt.Sprintf("web=%d;", project)
	for _, pair := range [][2]string{{"model", q.Model}, {"src", q.Source}, {"provider", q.Provider}, {"project", q.Project}} {
		if value := pair[1]; value != "" {
			if len(value) > 768 || strings.ContainsAny(value, ";\x00\r\n") {
				return "", invalid
			}
			key += "f." + pair[0] + "=" + value + ";"
		}
	}
	return key, nil
}

func (b *browser) watchUsage(v operation) error {
	if v.Op == "quota" {
		if v.Agent == "" || len(v.Agent) > 160 || strings.ContainsAny(v.Agent, "\t\r\n") {
			return invalid
		}
		if b.quotas == nil {
			b.quotas = map[string]bool{}
		}
		if !b.quotas[v.Agent] {
			if len(b.quotas) >= 64 {
				return invalid
			}
			b.quotas[v.Agent] = true
			return b.core.send(resource(RK_QUOTA, 0, 0, v.Agent))
		}
		if v.Intent == "refresh" {
			return b.core.send(msg{Kind: CMD_QUOTA, S1: v.Agent})
		}
		return nil
	}
	if v.Intent == "close" {
		for _, slot := range []*msg{&b.stats, &b.heat, &b.ranking, &b.choices} {
			if err := b.subscribe(slot, msg{}); err != nil {
				return err
			}
		}
		return nil
	}
	q := v.Usage
	prefix, err := q.key(b.core.ready.Project)
	if err != nil {
		return err
	}
	period := "range=" + q.Range
	if q.Range == "custom" {
		period += fmt.Sprintf(";from=%d;to=%d", q.From, q.To)
	}
	if v.Intent == "choices" {
		// 候选值只来自获准项目在该时段的实际记录，和当前排行分别订阅。
		return b.subscribe(&b.choices, resource(RK_USAGE, 0, 0, prefix+"group="+q.Group+";"+period))
	}
	period = prefix + period
	if b.choices.Kind != 0 {
		if err := b.subscribe(&b.choices, msg{}); err != nil {
			return err
		}
	}
	// 柱状图始终按模型画，切换排行不重算整张图。
	if b.stats.S1 != period || v.Intent == "refresh" {
		if err := b.subscribe(&b.stats, resource(RK_USAGE, 0, 0, period)); err != nil {
			return err
		}
	}
	heat := prefix + "days=182;metric=tokens"
	if b.heat.S1 != heat || v.Intent == "refresh" {
		if err := b.subscribe(&b.heat, resource(RK_USAGE_HEAT, 0, 0, heat)); err != nil {
			return err
		}
	}
	if q.Group == "model" {
		return b.subscribe(&b.ranking, msg{})
	}
	return b.subscribe(&b.ranking, resource(RK_USAGE, 0, 0, period+";group="+q.Group))
}

func usageChoices(m msg) object {
	var data struct {
		Group string `json:"group"`
		Rank  []struct {
			Key  string `json:"key"`
			Name string `json:"name"`
		} `json:"rank"`
	}
	if json.Unmarshal(m.Blob, &data) != nil {
		return nil
	}
	choices := []object{}
	for _, row := range data.Rank {
		if row.Key != "" {
			choices = append(choices, object{"name": row.Name, "key": row.Key})
		}
	}
	return object{"op": "usage", "part": "choices", "group": data.Group, "choices": choices}
}

// 按白名单拣出额度字段，供应商的原始错误可能含账号信息，只发错误类别。
func quotaEvent(m msg) object {
	var data struct {
		Source  string `json:"source"`
		Plan    string `json:"plan"`
		Kind    string `json:"kind"`
		At      int64  `json:"at"`
		Stale   bool   `json:"stale"`
		Waiting bool   `json:"waiting"`
		Asking  bool   `json:"asking"`
		Windows []struct {
			Name    string   `json:"name"`
			Percent *float64 `json:"used_pct"`
			Used    *float64 `json:"used"`
			Limit   *float64 `json:"limit"`
			Unit    string   `json:"unit"`
			Resets  int64    `json:"resets"`
		} `json:"windows"`
		Balance []struct {
			Amount   float64 `json:"amount"`
			Currency string  `json:"currency"`
			Kind     string  `json:"kind"`
		} `json:"balance"`
		Error *struct {
			Kind string `json:"kind"`
		} `json:"error"`
	}
	failed := m.I3 == RES_ERROR || m.I3 == RES_GONE || json.Unmarshal(m.Blob, &data) != nil
	return object{"op": "quota", "agent": m.S1, "failed": failed, "data": data}
}
