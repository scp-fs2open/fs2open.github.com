#include "missioneditor/sexp_tree_actions.h"
#include "missioneditor/sexp_tree_model.h"
#include "parse/sexp.h"
#include "parse/sexp_container.h"

#include <gtest/gtest.h>

namespace {

// A tree widget that only hands out handles and remembers the last one it was asked to expand
class RecordingTreeUI : public ISexpTreeUI {
  public:
	void* ui_insert_item(const char* /*text*/, NodeImage /*image*/, void* /*parent_handle*/, void* /*insert_after*/) override
	{
		return reinterpret_cast<void*>(++_next_handle);
	}
	void ui_delete_item(void* /*handle*/) override {}
	void ui_set_item_text(void* /*handle*/, const char* /*text*/) override {}
	void ui_set_item_image(void* /*handle*/, NodeImage /*image*/) override {}
	void* ui_get_child_item(void* /*handle*/) const override { return nullptr; }
	bool ui_has_children(void* /*handle*/) const override { return false; }
	void ui_expand_item(void* handle) override { last_expanded = handle; }
	void ui_select_item(void* /*handle*/) override {}
	void ui_ensure_visible(void* /*handle*/) override {}
	void ui_add_children_visual(int /*parent_node_index*/) override {}
	void ui_move_branch(int /*source_node*/, int /*parent_node*/) override {}
	void ui_expand_branch(void* /*handle*/) override {}
	void ui_notify_modified() override {}
	void ui_update_help(void* /*handle*/) override {}

	void* last_expanded = nullptr;

  private:
	intptr_t _next_handle = 0;
};

int add_node(SexpTreeModel& model, ISexpTreeUI& ui, int parent, int type, const char* text)
{
	const int node = model.allocate_node(parent);
	model.set_node(node, type, text);
	void* parent_handle = (parent >= 0) ? model.tree_nodes[parent].handle : nullptr;
	model.tree_nodes[node].handle = ui.ui_insert_item(text, NodeImage::OPERATOR, parent_handle, nullptr);
	return node;
}

} // namespace

TEST(SexpTreeActions, addedOperatorIsExpanded)
{
	SexpTreeModel model;
	RecordingTreeUI ui;
	SexpTreeActions actions(model, ui);

	const int root = add_node(model, ui, -1, SEXPT_OPERATOR | SEXPT_VALID, "and");
	add_node(model, ui, root, SEXPT_OPERATOR | SEXPT_VALID, "true");
	model.item_index = root;

	const int op = get_operator_index("not");
	ASSERT_GE(op, 0);
	actions.add_or_replace_operator(op, 0);

	// the new operator (and its default argument) shows, not just the operator it went under
	const int added = model.item_index;
	ASSERT_NE(added, root);
	EXPECT_STREQ(model.tree_nodes[added].text, "not");
	EXPECT_EQ(ui.last_expanded, model.tree_nodes[added].handle);
}

TEST(SexpTreeActions, replacingALaterModifierUsesTheModifierMenu)
{
	sexp_container map;
	map.container_name = "test-map";
	map.type = ContainerType::MAP | ContainerType::STRING_KEYS | ContainerType::STRING_DATA;
	map.map_data["alpha"] = "1";
	map.map_data["beta"] = "2";
	SCP_vector<sexp_container> containers{map};
	update_sexp_containers(containers, {});

	{
		SexpTreeModel model;
		RecordingTreeUI ui;
		SexpTreeActions actions(model, ui);

		const int data = add_node(model, ui, -1, SEXPT_CONTAINER_DATA | SEXPT_STRING | SEXPT_VALID, "test-map");
		add_node(model, ui, data, SEXPT_MODIFIER | SEXPT_STRING | SEXPT_VALID, "alpha");
		const int second = add_node(model, ui, data, SEXPT_MODIFIER | SEXPT_STRING | SEXPT_VALID, "alpha");

		// the menu for the second modifier is built from the container's own modifiers
		sexp_list_item* menu = model._opf.get_container_modifiers(data);
		ASSERT_NE(menu, nullptr);
		ASSERT_NE(menu->next, nullptr);
		const SCP_string picked = menu->next->text;
		menu->destroy();

		model.item_index = second;
		actions.add_or_replace_typed_data(1, true, 0, 1);

		EXPECT_EQ(SCP_string(model.tree_nodes[second].text), picked);
	}

	SCP_vector<sexp_container> none;
	update_sexp_containers(none, {});
}
