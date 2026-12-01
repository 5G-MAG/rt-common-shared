# License: 5G-MAG Public License (v1.0)
# Copyright: (C) 2026 British Broadcasting Corporation
#
# Licensed under the License terms and conditions for use, reproduction, and
# distribution of 5G-MAG software (the “License”).  You may not use this file
# except in compliance with the License.  You may obtain a copy of the License
# at https://www.5g-mag.com/reference-tools.  Unless required by applicable
# law or agreed to in writing, software distributed under the License is
# distributed on an “AS IS” BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.
#
# See the License for the specific language governing permissions and
# limitations under the License.

# HTTPRequest's own header/query-arg accessors, see the test's own file comment.
test_http_request_exe = executable('test_http_request', 'test_http_request.cc',
    dependencies : [libhttpxpp_dep],
    install : false)
test('test_http_request', test_http_request_exe, suite: 'unit', timeout: 60, protocol: 'exitcode')

# HTTPServer's TLS support, with a real GnuTLS client against a server started with a certificate and a key, see
# the test's own file comment.
test_http_server_tls_exe = executable('test_http_server_tls', 'test_http_server_tls.cc',
    dependencies : [libhttpxpp_dep],
    install : false)
test('test_http_server_tls', test_http_server_tls_exe, suite: 'unit', timeout: 120, protocol: 'exitcode')
