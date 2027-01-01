/*
 * Copyright (C) Volition, Inc. 1999.  All rights reserved.
 *
 * All source code herein is the property of Volition, Inc. You may not sell 
 * or otherwise commercially exploit the source or things you created based on the 
 * source.
 *
*/



#ifndef _EVENTEDITOR_H
#define _EVENTEDITOR_H

#include "sexp_tree_view.h"
#include "missioneditor/sexp_annotation_model.h"
#include "mission/missiongoals.h"
#include "mission/missionmessage.h"


class event_sexp_tree : public sexp_tree_view
{
public:
	// for tooltips
	INT_PTR OnToolHitTest(CPoint point, TOOLINFO *pTI) const;
	BOOL OnToolTipText(UINT id, NMHDR * pNMHDR, LRESULT *pResult);

	void edit_comment(HTREEITEM h);
	void edit_bg_color(HTREEITEM h);
	SCP_string get_node_comment(int node_index) const override;
	SCP_string get_item_comment(HTREEITEM h, int node_index) const override;

	// Set by event_editor during initialization
	SexpAnnotationModel* m_annotations = nullptr;

protected:
	virtual void PreSubclassWindow();
	virtual void OnCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);

	CStringA m_tooltiptextA;
	CStringW m_tooltiptextW;

	DECLARE_MESSAGE_MAP()
};

void event_annotation_swap_image(event_sexp_tree *tree, HTREEITEM handle, event_annotation &ea);


/////////////////////////////////////////////////////////////////////////////
// event_editor dialog

class event_editor : public CDialog, public SexpTreeEditorInterface
{
// Construction
public:
	int getRootReturnType() const override;
	int onRootDeleted(int formula_node) override;
	void onRootRenamed(int formula_node, const char* new_name) override;
	void onRootInserted(int old_formula, int new_formula) override;
	void onRootMoved(int node1, int node2, bool insert_before) override;
	SCP_vector<SCP_string> getMessages() override;
	bool hasDefaultMessageParameter() override;

	void update_persona();
	void save();
	int save_message(int num);
	void update_cur_message();
	HTREEITEM get_event_handle(int num);
	int get_event_num(HTREEITEM handle);
	void reset_event(int num, HTREEITEM after);
	void save_event(int e);
	void move_handler(int node1, int node2, bool insert_before);
	void insert_handler(int old, int node);
	void close_discarding_changes();
	void close_offering_changes() { OnButtonCancel(); }
	int query_modified();
	void OnOK();		// default MFC OK behavior
	void OnCancel();	// default MFC Cancel behavior
	void create_tree();
	void load_tree();
	int modified;
	int select_sexp_node;
	event_editor(CWnd* pParent = NULL);   // standard constructor

// Dialog Data
	//{{AFX_DATA(event_editor)
	enum { IDD = IDD_EVENT_EDITOR };
	event_sexp_tree	m_event_tree;
	int		m_repeat_count;
	int		m_trigger_count;
	UINT	m_interval;
	int		m_event_score;
	int		m_chain_delay;
	BOOL	m_chained;
	BOOL	m_use_msecs;
	CString	m_obj_text;
	CString	m_obj_key_text;
	CString	m_avi_filename;
	CString	m_message_name;
	CString	m_message_text;
	CString m_message_note;
	int		m_persona;
	CString	m_wave_filename;
	int		m_cur_msg, m_cur_msg_old;
	int		m_team;
	int		m_message_team;
	int		m_last_message_node;
	int		m_log_true;
	int		m_log_false;
	int		m_log_always_false;
	int		m_log_1st_repeat;
	int		m_log_last_repeat;
	int		m_log_1st_trigger;
	int		m_log_last_trigger;
	int		m_log_state_change;
	//}}AFX_DATA

	HICON m_play_icon;
	HICON m_move_to_top_icon;
	HICON m_move_up_icon;
	HICON m_move_down_icon;
	HICON m_move_to_bottom_icon;

// Overrides
	// ClassWizard generated virtual function overrides
	//{{AFX_VIRTUAL(event_editor)
	public:
	virtual BOOL DestroyWindow();
	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	//}}AFX_VIRTUAL

// Implementation
protected:

	// Generated message map functions
	//{{AFX_MSG(event_editor)
	virtual BOOL OnInitDialog();
	afx_msg void OnRclickEventTree(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnBeginlabeleditEventTree(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnEndlabeleditEventTree(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnButtonNewEvent();
	afx_msg void OnDelete();
	afx_msg void OnButtonOk();
	afx_msg void OnButtonCancel();
	afx_msg void OnClose();
	afx_msg void OnSelchangedEventTree(NMHDR* pNMHDR, LRESULT* pResult);
	afx_msg void OnUpdateRepeatCount();
	afx_msg void OnUpdateTriggerCount();
	afx_msg void OnChained();
	afx_msg void OnInsert();
	afx_msg void OnSelchangeMessageList();
	afx_msg void OnNewMsg();
	afx_msg void OnInsertMsg();
	afx_msg void OnDeleteMsg();
	afx_msg void OnMsgNote();
	afx_msg void OnBrowseAvi();
	afx_msg void OnBrowseWave();
	afx_msg void OnSelchangeWaveFilename();
	afx_msg void OnPlay();
	afx_msg void OnUpdateStuff();
	afx_msg void OnSelchangeTeam();
	afx_msg void OnSelchangeMessageTeam();
	afx_msg void OnDblclkMessageList();
	afx_msg void OnEventMoveToTop();
	afx_msg void OnEventMoveUp();
	afx_msg void OnEventMoveDown();
	afx_msg void OnEventMoveToBottom();
	afx_msg void OnMessageMoveToTop();
	afx_msg void OnMessageMoveUp();
	afx_msg void OnMessageMoveDown();
	afx_msg void OnMessageMoveToBottom();
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

private:
	int cur_event;
	void update_cur_event();
	void move_event(bool up, bool all_the_way);
	void move_message(bool up, bool all_the_way);
	void update_move_buttons();
	void rename_message_references(const SCP_string &old_name, const SCP_string &new_name);
	SCP_string unique_new_message_name() const;
	SCP_vector<int> m_sig;
	SCP_vector<mission_event> m_events;
	SCP_vector<MMessage> m_messages;
	SCP_vector<std::pair<SCP_string, SCP_string>> m_message_renames;	// old and new names, in order
	SexpAnnotationModel m_annotation_model;
	int m_wave_id;
};

extern event_editor *Event_editor_dlg; // global reference needed by event tree class

#endif
