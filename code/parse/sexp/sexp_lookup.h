#pragma once

#include "parse/sexp/DynamicSEXP.h"
#include "parse/sexp.h"

namespace sexp {

/**
 * @brief Returns the maximum SEXP id, exclusive, or alternatively the id that would be used by the next scripted SEXP.
 */
int operator_upper_bound();

/**
 * @brief Adds the sexp to the dynamic SEXP system
 *
 * The pointer is transferred to the ownership of the SEXP system and may not be deleted by outside code.
 *
 * @warning The new SEXP name is not validated! If the name conflicts with an existing name then this SEXP will not be
 * usable!
 *
 * @param sexp The sexp to add
 * @param type The type of the SEXP
 * 
 * @return The operator id of the SEXP
 */
int add_dynamic_sexp(std::unique_ptr<DynamicSEXP>&& sexp, sexp_oper_type type = sexp_oper_type::ACTION);

/**
 * @brief Given an operator constant, return the associated dynamic SEXP
 * @param operator_const The operator constant to check
 * @return The SEXP pointer or @c nullptr if the constant is not known.
 */
DynamicSEXP* get_dynamic_sexp(int operator_const);

/**
 * @brief A checksum of the built-in SEXP operators: each one's name and number
 *
 * Multiplayer SEXP packets name operators by number, so server and clients must agree on this.
 */
uint builtin_operator_fingerprint();

/**
 * @brief A checksum of the dynamic SEXPs: each one's name, number, argument counts, argument types, return type,
 * whether it runs on multiplayer clients and, for an AI SEXP, whether it has a player order
 */
uint dynamic_operator_fingerprint();

/**
 * @brief Whether this machine's dynamic SEXPs require the server and the client to have the same list
 *
 * A Lua AI SEXP does on either side: its number is sent as an AI goal mode, and its player order position is sent with
 * squad orders. A SEXP that runs on clients does only on the server, since only the server sends those calls.
 * @param on_server true for the server's own list, false for a client's
 */
bool dynamic_sexps_must_match(bool on_server);

/**
 * @brief Given a category name, return the category index
 * @param name The category name
 * @return The category index or OP_CATEGORY_NONE if not found
 */
int get_category(const SCP_string& name);

/**
 * @brief Given a category and a subcategory name, return the subcategory index
 * @param name The subcategory name
 * @param category The parent category
 * @return The subcategory index or OP_SUBCATEGORY_NONE if not found
 */
int get_subcategory(const SCP_string& name, int category);

/**
 * @brief Given a subcategory constant, return its parent category
 * @param subcategory_id The subcategory constant to check
 * @return The category or OP_CATEGORY_NONE if there isn't one
 */
int get_category_of_subcategory(int subcategory_id);

/**
 * @brief Dynamically add a new category to the SEXP system
 *
 * @warning Category names must be globally unique! This is not validated by this function.
 *
 * @param name The display name of the category
 * @return The new category identifier
 */
int add_category(const SCP_string& name);

int increment_enum_list_id();

/**
 * @brief Dynamically add a new subcategory to the SEXP system
 *
 * @warning Subcategory names must be globally unique! This is not validated by this function.
 *
 * @param parent_category The parent category of this category
 * @param name The display name of the subcategory
 * @return The new subcategory identifier
 */
int add_subcategory(int parent_category, const SCP_string& name);

/**
 * @brief Initializes the dynamic SEXP system
 *
 * This parses the SEXP table and initializes the resources required for dynamic SEXPs.
 */
void dynamic_sexp_init();

/**
 * @brief Frees the registered dynamic SEXPs
 *
 * @warning This just makes sure that the resources of the SEXPs are freed in an orderly fashion. This does not clean up
 * the Operators vector of the SEXP system so it should only be used at game shutdown.
 */
void dynamic_sexp_shutdown();

}
