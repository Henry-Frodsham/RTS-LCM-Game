All Agent written code must be compliant with these rules
1. All interthread communication must be mediated through an event queue
2. Valgrind must be used periodically to verify branches before they are merged to production.
3. New code should never hinder the ability to implement new functionality, for instance hard coding the list of current meshes in an obscure location is strictly forbidden.
4. Performance profiler and other tools installable via vcpkg must be used to investigate changes potentially introducing memory leaks or high execution time.
5. EventBus and EventQueue architecture must always be the standard, unless using it is inappropriate.
6. All files must respect, credit or reference any dependancies under a license agreement. no library should be used that places restrictions on commercial redistribution.
7. All code produced must be compliant with pre established Lint standards, enforced via cpplint.
8. All code produced must have corresponding doctests, covering edge cases, failing tests and normal operation.
9. All tests made via doctest must be verifiably deterministic.
10. All new files must include the copyright notice.
11. All dependancies must either be installed via vcpkg or included in vendor/. vcpkg should be the primary option. this rule only applies to libraries directly linking with the code, not external IDES or testing tools.
12. All changes to the windows build must also be reflected to the linux build, any tests on the windows build must be run on the linux build too, though these can happen in any order and linux testing only needs to happen just before the commit is finalised.
13. All new code must follow the same error reporting pattern, new error codes should be created where appropriate.
14. all game logic must be renderer agnostic, platform agnostic (unless unavoidable) and input device agnostic
15. Write concise and clear code comments only where code function is not clear.
16. Avoid over engineering, use the most concise and readable solution to a given problem.
17. Any and all c++ source files must remain editable in visual studio 2022.

