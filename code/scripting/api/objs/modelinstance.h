#pragma once

#include "scripting/ade_api.h"

#include "model/model.h"

namespace scripting {
namespace api {

// The signature of the object a model instance belongs to, or -1 if it belongs to none.  Handles store this so that they
// can tell when their instance number has been reused.
int model_instance_owner_signature(int pmi_id);

// Reads the value at stack_pos, which must be a Textures or TextureMaps handle, as the instance whose replacement
// textures are to be shared
polymodel_instance *get_texture_source_instance(lua_State *L, int stack_pos);

// Makes dest share src's replacement textures.  Both must use the same model, since replacement slots are laid out per model.
void model_instance_share_replacement_textures(lua_State *L, polymodel_instance *dest, polymodel_instance *src);

class modelinstance_h
{
 protected:
	int _pmi_id;
	int _owner_sig;
	int _model_num;

 public:
	explicit modelinstance_h(int pmi_id);
	explicit modelinstance_h(polymodel_instance *pmi);
	modelinstance_h();

	polymodel_instance *Get() const;
	int GetID() const;

	polymodel *GetModel() const;
	int GetModelID() const;

	bool isValid() const;
};
DECLARE_ADE_OBJ(l_ModelInstanceTextures, modelinstance_h);
DECLARE_ADE_OBJ(l_ModelInstance, modelinstance_h);

class submodelinstance_h
{
protected:
	int _pmi_id;
	int _submodel_num;
	int _owner_sig;
	int _model_num;

public:
	explicit submodelinstance_h(int pmi_id, int submodel_num);
	explicit submodelinstance_h(polymodel_instance *pmi, int submodel_num);
	submodelinstance_h();

	polymodel_instance *GetModelInstance() const;
	int GetModelInstanceID() const;

	polymodel *GetModel() const;
	int GetModelID() const;

	submodel_instance *Get() const;
	bsp_info *GetSubmodel() const;
	int GetSubmodelIndex() const;

	bool isValid() const;
};
DECLARE_ADE_OBJ(l_SubmodelInstance, submodelinstance_h);

class modelsubmodelinstances_h : public modelinstance_h
{
 public:
	 modelsubmodelinstances_h(polymodel_instance *pmi);
	 modelsubmodelinstances_h();
};
DECLARE_ADE_OBJ(l_ModelSubmodelInstances, modelsubmodelinstances_h);

}
}




