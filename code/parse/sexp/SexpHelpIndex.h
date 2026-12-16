#pragma once

#include "globalincs/pstypes.h"

namespace sexp {

/**
 * One ranked hit from SexpHelpIndex::query().
 */
struct SexpHelpSearchResult {
	int op_index;        // index into Operators[]
	float score;
	SCP_string snippet;   // short excerpt of the matched help text, for display
};

/**
 * Word-level inverted-index full-text search over SEXP operator names and help text
 * (Operators[].text + Sexp_help[].help), with a Levenshtein-distance fallback against
 * the index's own vocabulary for single typo'd words.
 *
 * Must be built after all SEXP operators are registered, including script-registered
 * DynamicSEXPs, so call build() on demand (e.g. the first time a search UI needs it)
 * rather than at static-init time.
 */
class SexpHelpIndex {
public:
	// Builds the index from the current contents of Operators and Sexp_help. Operators only
	// grows after sexp_startup() (including script-registered DynamicSEXPs), so op_index values
	// handed out by query() stay valid for the process lifetime once built.
	void build();

	bool isBuilt() const { return _built; }

	// Tokenizes 'query_text', scores every operator against it, and returns the top
	// 'max_results' matches sorted by descending score. Empty query -> empty result.
	//
	// If 'allowed_ops' is non-null, only those operators are scored or returned at all -- the
	// restriction applies *before* ranking and truncation, not after, so a valid-but-low-scoring
	// operator isn't lost to a top-N cutoff computed over the unrestricted set.
	SCP_vector<SexpHelpSearchResult> query(const SCP_string& query_text, size_t max_results = 20,
		const SCP_unordered_set<int>* allowed_ops = nullptr) const;

private:
	struct Posting {
		int op_index;
		bool in_name;     // true if the match was in the operator's name, false if in its help text
		uint16_t term_freq;
	};

	struct SexpHelpDoc {
		int op_index;
		SCP_string name_text;   // Operators[op_index].text, for snippet/exact lookups
		SCP_string help_text;   // Sexp_help[...].help (may be empty), for snippets
	};

	static SCP_vector<SCP_string> tokenize(const SCP_string& text);

	// Finds the closest vocabulary word to 'word' within a length-relative edit-distance
	// threshold. Returns an empty string if nothing is close enough.
	SCP_string closestVocabularyWord(const SCP_string& word) const;

	bool _built = false;

	SCP_unordered_map<SCP_string, SCP_vector<Posting>> _postings;
	SCP_vector<SCP_string> _vocabulary;
	SCP_vector<SexpHelpDoc> _docs; // indexed by op_index
	size_t _doc_count = 0;
};

// Lazily-built, process-wide index; use this unless a test needs its own instance.
SexpHelpIndex& sexp_help_index();

} // namespace sexp
