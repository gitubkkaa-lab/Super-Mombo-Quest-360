// uGUI layout groups: Vertical/HorizontalLayoutGroup stacking their active children, as Unity's layout pass does.
// Kept simple: children keep their own size on the stacking axis; on the other axis they fill the group when it
// controls and expands them.
#include "scripts.h"

namespace mq {

class LayoutGroupBase : public Component {
public:
	bool vertical = true;
	float padL = 0, padR = 0, padT = 0, padB = 0, spacing = 0;
	int alignment = 0;
	bool controlW = false, controlH = false, expandW = false, expandH = false;
	void awake() override
	{
		const Json &p = field("m_Padding");
		if (p.is_object()) {
			padL = p["m_Left"].f();
			padR = p["m_Right"].f();
			padT = p["m_Top"].f();
			padB = p["m_Bottom"].f();
		}
		spacing = ffloat(this, "m_Spacing");
		alignment = fint(this, "m_ChildAlignment");
		controlW = fbool(this, "m_ChildControlWidth");
		controlH = fbool(this, "m_ChildControlHeight");
		expandW = fbool(this, "m_ChildForceExpandWidth");
		expandH = fbool(this, "m_ChildForceExpandHeight");
	}
	static bool ignored(GameObject *c)
	{
		Component *le = c->get("LayoutElement");
		return le && le->enabled && field_bool(le, "m_IgnoreLayout");
	}
	static bool field_bool(Component *c, const char *name) { return c->field(name).i() != 0; }
	void layout()
	{
		if (!go->is_rect)
			return;
		Rect pr = rect_of(go);
		float innerW = pr.size().x - padL - padR, innerH = pr.size().y - padT - padB;
		std::vector<GameObject *> kids;
		for (GameObject *c : go->children)
			if (c->active_self && c->is_rect && !ignored(c))
				kids.push_back(c);
		if (kids.empty())
			return;
		std::vector<Vec2> sizes;
		float total = 0;
		for (GameObject *c : kids) {
			Vec2 s = rect_of(c).size();
			if (vertical && controlW && expandW)
				s.x = innerW;
			if (!vertical && controlH && expandH)
				s.y = innerH;
			sizes.push_back(s);
			total += vertical ? s.y : s.x;
		}
		total += spacing * (float)(kids.size() - 1);
		static const float frac[3] = { 0, 0.5f, 1 };
		float ax = frac[alignment % 3], ay = frac[std::min(alignment / 3, 2)];
		float cursor = vertical ? padT + (innerH - total) * ay : padL + (innerW - total) * ax;
		for (size_t i = 0; i < kids.size(); i++) {
			GameObject *c = kids[i];
			Vec2 s = sizes[i];
			float left, top;
			if (vertical) {
				top = cursor;
				left = padL + (innerW - s.x) * ax;
				cursor += s.y + spacing;
			} else {
				left = cursor;
				top = padT + (innerH - s.y) * ay;
				cursor += s.x + spacing;
			}
			RectData &r = c->rect;
			r.anchor_min = r.anchor_max = { 0, 1 };
			r.size = s;
			r.anchored = { left + r.pivot.x * s.x, -top - (1 - r.pivot.y) * s.y };
		}
	}
	void start() override { layout(); }
	void late_update(float) override { layout(); }
};

class VerticalLayoutGroup : public LayoutGroupBase {
public:
	MQ_CLONE(VerticalLayoutGroup)
	void awake() override
	{
		vertical = true;
		LayoutGroupBase::awake();
	}
};
MQ_BEHAVIOUR(VerticalLayoutGroup, "VerticalLayoutGroup");

class HorizontalLayoutGroup : public LayoutGroupBase {
public:
	MQ_CLONE(HorizontalLayoutGroup)
	void awake() override
	{
		vertical = false;
		LayoutGroupBase::awake();
	}
};
MQ_BEHAVIOUR(HorizontalLayoutGroup, "HorizontalLayoutGroup");

} // namespace mq
